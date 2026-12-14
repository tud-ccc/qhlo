//===- CallableBindingAnalysis.cpp - Borrowed entry contracts -------------===//
#include "quantum-mlir/Conversion/QILLRToQuantum/CallableBindingAnalysis.h"

#include "mlir/IR/SymbolTable.h"
#include "quantum-mlir/Dialect/QILLR/IR/QILLRAccess.h"
#include "quantum-mlir/Dialect/QILLR/IR/QILLROps.h"

#include "llvm/ADT/DenseMap.h"
#include "llvm/ADT/STLExtras.h"

namespace mlir::qillr {
static SmallVector<Value> quantumOperands(Operation* op)
{
    SmallVector<Value> references;
    for (Value value : op->getOperands())
        if (isa<QRegType>(value.getType())) references.push_back(value);
    return references;
}

bool CallableBindingAnalysis::distinctRoots(Value lhs, Value rhs) const
{
    if (lhs == rhs) return false;
    if (lhs.getDefiningOp<AllocOp>() || rhs.getDefiningOp<AllocOp>())
        return true;
    auto a = dyn_cast<BlockArgument>(lhs);
    auto b = dyn_cast<BlockArgument>(rhs);
    if (!a || !b || a.getOwner() != b.getOwner()) return false;
    Operation* parent = a.getOwner()->getParentOp();
    if (isa<GateOp>(parent)) return proven.contains(parent);
    if (isa<CtrlOp>(parent)) return areDisjoint(quantumOperands(parent));
    return false;
}

bool CallableBindingAnalysis::areDisjoint(ValueRange references) const
{
    SmallVector<RegisterAccessSegment> segments;
    for (Value reference : references) {
        auto resolved = resolveRegisterReference(reference);
        if (failed(resolved) || resolved->hasUnknownProvenance) return false;
        for (auto segment : resolved->segments) {
            for (auto previous : segments) {
                ResolvedRegisterAccess a{{segment}, segment.count, false};
                ResolvedRegisterAccess b{{previous}, previous.count, false};
                auto overlap = getRegisterOverlap(a, b);
                if (overlap == ReferenceOverlap::Overlapping) return false;
                if (overlap == ReferenceOverlap::Unknown
                    && !distinctRoots(segment.reg, previous.reg))
                    return false;
            }
            segments.push_back(segment);
        }
    }
    return true;
}

CallableBindingAnalysis::CallableBindingAnalysis(Operation* scope)
        : scope(scope)
{
    SmallVector<GateOp> pending;
    scope->walk([&](GateOp gate) {
        unsigned count = llvm::count_if(
            gate.getFunctionType().getInputs(),
            [](Type type) { return isa<QRegType>(type); });
        if (count <= 1)
            proven.insert(gate);
        else
            pending.push_back(gate);
    });
    bool changed;
    do {
        changed = false;
        for (GateOp gate : pending) {
            if (proven.contains(gate) || !gate.isPrivate()) continue;
            auto uses = SymbolTable::getSymbolUses(gate, gate->getParentOp());
            if (!uses) continue;
            bool valid =
                llvm::all_of(*uses, [&](const SymbolTable::SymbolUse &use) {
                    auto call = dyn_cast<GateCallOp>(use.getUser());
                    return call
                           && SymbolTable::lookupNearestSymbolFrom(
                                  call,
                                  call->getAttrOfType<FlatSymbolRefAttr>(
                                      "callee"))
                                  == gate
                           && areDisjoint(quantumOperands(call));
                });
            if (valid) {
                proven.insert(gate);
                changed = true;
            }
        }
    } while (changed);
}

/// A controlled call must not hide a nonunitary effect in a callee. Cycles
/// without a completed summary are conservatively unsupported here.
static bool isUnitaryGate(
    GateOp gate,
    llvm::DenseMap<Operation*, bool> &summaries,
    llvm::DenseSet<Operation*> &active)
{
    if (auto summary = summaries.find(gate); summary != summaries.end())
        return summary->second;
    if (!active.insert(gate).second) return false;
    auto walk = gate.getBody().walk([&](Operation* op) -> WalkResult {
        if (isa<MeasureOp, ResetOp, AllocOp, AllocResultOp, DeallocOp>(op))
            return WalkResult::interrupt();
        if (auto call = dyn_cast<GateCallOp>(op)) {
            auto callee = SymbolTable::lookupNearestSymbolFrom<GateOp>(
                call,
                call->getAttrOfType<FlatSymbolRefAttr>("callee"));
            if (!callee || !isUnitaryGate(callee, summaries, active))
                return WalkResult::interrupt();
        }
        return WalkResult::advance();
    });
    active.erase(gate);
    bool unitary = !walk.wasInterrupted();
    summaries[gate] = unitary;
    return unitary;
}

LogicalResult CallableBindingAnalysis::check() const
{
    auto result = scope->walk([&](GateOp gate) -> WalkResult {
        if (proven.contains(gate)) return WalkResult::advance();
        gate.emitError("requires proven-disjoint quantum formals");
        return WalkResult::interrupt();
    });
    if (result.wasInterrupted()) return failure();
    llvm::DenseMap<Operation*, bool> summaries;
    llvm::DenseSet<Operation*> active;
    auto controls = scope->walk([&](GateCallOp call) -> WalkResult {
        if (!call->getParentOfType<CtrlOp>()) return WalkResult::advance();
        auto callee = SymbolTable::lookupNearestSymbolFrom<GateOp>(
            call,
            call->getAttrOfType<FlatSymbolRefAttr>("callee"));
        if (callee && isUnitaryGate(callee, summaries, active))
            return WalkResult::advance();
        call.emitError(
            "requires a proven-unitary callee in a controlled region");
        return WalkResult::interrupt();
    });
    return failure(controls.wasInterrupted());
}
} // namespace mlir::qillr

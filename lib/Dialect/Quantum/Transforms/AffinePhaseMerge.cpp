/// Merges Rz or native T phases with equal affine predicates.
///
/// @file

#include "quantum-mlir/Dialect/QPU/IR/QPUOps.h"
#include "quantum-mlir/Dialect/Quantum/Analysis/AffinePhaseAnalysis.h"
#include "quantum-mlir/Dialect/Quantum/IR/QuantumOps.h"
#include "quantum-mlir/Dialect/Quantum/Interfaces/NativePhaseOpInterface.h"
#include "quantum-mlir/Dialect/Quantum/Transforms/Passes.h"

#include <cassert>
#include <llvm/ADT/APInt.h>
#include <llvm/ADT/MapVector.h>
#include <llvm/ADT/STLExtras.h>
#include <llvm/Support/Debug.h>
#include <mlir/Dialect/Arith/IR/Arith.h>
#include <mlir/Dialect/SCF/IR/SCF.h>
#include <mlir/IR/Builders.h>
#include <mlir/IR/BuiltinOps.h>
#include <mlir/IR/Dominance.h>
#include <mlir/Interfaces/ControlFlowInterfaces.h>
#include <mlir/Interfaces/SideEffectInterfaces.h>

#define DEBUG_TYPE "quantum-affine-phase-merge"

namespace mlir::quantum {

#define GEN_PASS_DEF_AFFINEPHASEMERGE
#include "quantum-mlir/Dialect/Quantum/Transforms/Passes.h.inc"

namespace {

static bool permitsPhaseTransport(Operation* operation)
{
    if (isa<scf::IfOp>(operation)) {
        for (Region &region : operation->getRegions())
            for (Operation &nested : region.getOps())
                if (!isa<RegionBranchTerminatorOpInterface>(nested)
                    && !permitsPhaseTransport(&nested))
                    return false;
        return true;
    }
    // Register regrouping preserves the quantum state despite memory
    // annotations.
    if (isa<SplitOp, MergeOp>(operation)) return true;
    if (operation->getNumRegions() || !isMemoryEffectFree(operation))
        return false;
    if (operation->hasTrait<Unitary>() || operation->hasTrait<Hermitian>())
        return true;
    return isPure(operation);
}

/// A frozen plan; predicate facts are read only before mutation.
struct PhaseGroup {
    explicit PhaseGroup(const AffinePhaseCandidate &candidate)
            : first(candidate),
              gates{candidate.operation}
    {}

    bool tryAppend(
        const AffinePhaseCandidate &candidate,
        const DominanceInfo &dominance)
    {
        auto* operation = candidate.operation;
        auto* survivor = gates.front();
        if (operation->getBlock() != survivor->getBlock()
            || !gates.back()->isBeforeInBlock(operation))
            return false;
        if (auto rotation = dyn_cast<RzOp>(operation)) {
            auto first = cast<RzOp>(survivor);
            if (rotation.getTheta().getType() != first.getTheta().getType()
                || !dominance.properlyDominates(rotation.getTheta(), first))
                return false;
        }
        for (auto* between = gates.back()->getNextNode(); between != operation;
             between = between->getNextNode())
            if (!permitsPhaseTransport(between)) return false;
        auto equal = provePhasePredicatesEqual(first, candidate);
        if (failed(equal) || *equal != gf2::PredicateProof::Proven)
            return false;
        gates.push_back(operation);
        return true;
    }

    bool merge()
    {
        if (gates.size() < 2) return false;
        auto* survivor = gates.front();
        OpBuilder builder(survivor);
        if (auto rotation = dyn_cast<RzOp>(survivor)) {
            Value theta = rotation.getTheta();
            // Preserve the dialect's lexical floating-point addition order.
            for (auto* operation : llvm::drop_begin(gates))
                theta = builder.createOrFold<arith::AddFOp>(
                    survivor->getLoc(),
                    theta,
                    cast<RzOp>(operation).getTheta());
            rotation.getThetaMutable().assign(theta);
        } else {
            llvm::APInt exponent(3, 0);
            for (auto* operation : gates)
                exponent +=
                    cast<NativePhaseOpInterface>(operation).getExponent();
            Value result = createNativePhase(
                builder,
                survivor->getLoc(),
                survivor->getOperand(0),
                exponent);
            survivor->getResult(0).replaceAllUsesWith(result);
        }
        for (auto* operation : llvm::drop_begin(gates)) {
            operation->getResult(0).replaceAllUsesWith(
                operation->getOperand(0));
            operation->erase();
        }
        if (!isa<RzOp>(survivor)) survivor->erase();
        return true;
    }

    AffinePhaseCandidate first;
    llvm::SmallVector<Operation*> gates;
};

static bool
mergePhases(qpu::CircuitOp circuit, AffinePhaseAnalysis &analysis, bool native)
{
    DominanceInfo dominance(circuit);
    using Key = llvm::SmallVector<const gf2::AffineExpr*>;
    llvm::MapVector<Key, llvm::SmallVector<PhaseGroup>> groups;
    auto candidates = analysis.collectPhaseCandidates();
    assert(
        succeeded(candidates) && "Analysis succeeded before planning rewrites");
    for (const auto &candidate : *candidates) {
        if (native ? !isa<TOp, TdgOp>(candidate.operation)
                   : !isa<RzOp>(candidate.operation))
            continue;
        Key key;
        for (const auto &predicate : candidate.predicates)
            key.push_back(predicate.get());
        auto &compatible = groups[key];
        if (llvm::none_of(compatible, [&](PhaseGroup &group) {
                return group.tryAppend(candidate, dominance);
            }))
            compatible.emplace_back(candidate);
    }
    bool changed = false;
    // Every proof and insertion decision precedes the first edit.
    for (auto &[key, compatible] : groups)
        for (auto &group : compatible) changed |= group.merge();
    return changed;
}

struct AffinePhaseMergePass : impl::AffinePhaseMergeBase<AffinePhaseMergePass> {
    using AffinePhaseMergeBase::AffinePhaseMergeBase;

    void runOnOperation() override;
};

} // namespace

void AffinePhaseMergePass::runOnOperation()
{
    if (target != "rz" && target != "t") {
        getOperation().emitOpError("expected target=rz or target=t");
        return signalPassFailure();
    }
    [[maybe_unused]] size_t circuitIndex = 0;
    bool changed = false;
    auto result =
        getOperation().walk<WalkOrder::PreOrder>([&](qpu::CircuitOp circuit) {
            auto &analysis = getChildAnalysis<AffinePhaseAnalysis>(circuit);
            auto analyzed = analysis.analyze();
            LLVM_DEBUG(analysis.print(llvm::dbgs(), circuitIndex++));
            if (failed(analyzed)) {
                const auto &failure = *analysis.getFailure();
                auto* operation = failure.operation ? failure.operation
                                                    : circuit.getOperation();
                operation->emitOpError("affine phase analysis failed: ")
                    << failure.reason;
                return WalkResult::interrupt();
            }
            changed |= mergePhases(circuit, analysis, target == "t");
            return WalkResult::advance();
        });
    if (!changed) markAllAnalysesPreserved();
    if (result.wasInterrupted()) signalPassFailure();
}

std::unique_ptr<Pass> createAffinePhaseMergePass()
{ return std::make_unique<AffinePhaseMergePass>(); }

std::unique_ptr<Pass>
createAffinePhaseMergePass(const AffinePhaseMergeOptions &options)
{ return std::make_unique<AffinePhaseMergePass>(options); }

} // namespace mlir::quantum

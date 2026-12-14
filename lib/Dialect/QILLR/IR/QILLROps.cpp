/// Implements the QILLR dialect ops.
///
/// @file
/// @author     Lars Schütze (lars.schuetze@tu-dresden.de)

#include "quantum-mlir/Dialect/QILLR/IR/QILLROps.h"

#include "mlir/IR/Builders.h"
#include "mlir/IR/BuiltinTypes.h"
#include "mlir/IR/OpDefinition.h"
#include "mlir/IR/Operation.h"
#include "mlir/IR/TypeUtilities.h"
#include "mlir/Interfaces/FunctionImplementation.h"
#include "mlir/Transforms/InliningUtils.h"
#include "quantum-mlir/Dialect/QILLR/IR/QILLRAccess.h"
#include "quantum-mlir/Dialect/QILLR/IR/QILLRAssembly.h"
#include "quantum-mlir/Dialect/QILLR/IR/QILLRBase.h"

#include <algorithm>
#include <limits>
#include <llvm/ADT/DynamicAPInt.h>
#include <llvm/IR/PassManager.h>
#include <llvm/Support/LogicalResult.h>
#include <mlir/Transforms/DialectConversion.h>
#include <optional>
#define DEBUG_TYPE "qillr-ops"

using namespace mlir;
using namespace mlir::qillr;

//===- Generated implementation -------------------------------------------===//

#define GET_OP_CLASSES
#include "quantum-mlir/Dialect/QILLR/IR/QILLROps.cpp.inc"

//===----------------------------------------------------------------------===//
// QILLRDialect Interfaces
//===----------------------------------------------------------------------===//

namespace {
/// This class defines the interface for handling inlining with gate operations.
struct QILLRInlinerInterface : public DialectInlinerInterface {
    using DialectInlinerInterface::DialectInlinerInterface;

    //===--------------------------------------------------------------------===//
    // Analysis Hooks
    //===--------------------------------------------------------------------===//

    /// Views bind directly; lifetime-changing bodies require owned actuals.
    bool isLegalToInline(
        Operation* call,
        Operation* callable,
        bool wouldBeCloned) const final
    {
        auto gateCall = llvm::dyn_cast<GateCallOp>(call);
        if (gateCall && llvm::any_of(gateCall.getOperands(), [](Value value) {
                return value.getDefiningOp<SubviewOp>()
                       || value.getDefiningOp<ConcatOp>();
            })) {
            bool releasesStorage = false;
            callable->walk([&](DeallocOp) { releasesStorage = true; });
            if (releasesStorage) return false;
        }
        return true;
    }

    /// All operations can be inlined.
    bool isLegalToInline(Operation*, Region*, bool, IRMapping &) const final
    { return true; }

    /// All gate bodies can be inlined.
    bool isLegalToInline(Region*, Region*, bool, IRMapping &) const final
    { return true; }

    //===--------------------------------------------------------------------===//
    // Transformation Hooks
    //===--------------------------------------------------------------------===//

    /// Handle the given inlined terminator by replacing it with a new operation
    /// as necessary.
    void handleTerminator(Operation* op, Block* newDest) const final
    {
        auto returnOp = llvm::dyn_cast<qillr::ReturnOp>(op);
        if (!returnOp) return;

        op->erase();
    };

    /// Handle the given inlined terminator by replacing its operands
    void handleTerminator(Operation* op, ValueRange valuesToRepl) const final
    {
        auto returnOp = llvm::dyn_cast<qillr::ReturnOp>(op);
        if (!returnOp) return;
    };
};
} // namespace

//===----------------------------------------------------------------------===//
// QILLRDialect Operations
//===----------------------------------------------------------------------===//

namespace {
// Operation constraints guarantee that the type is a register reference.
int64_t getRegisterSize(Type type)
{ return llvm::cast<QRegType>(type).getSize(); }

// Operands overlap illegally only when the same broadcast lane uses the
// same qubit twice. Overlapping sets alone do not prove this (e.g. a swap).
bool lanesProvablyOverlap(
    const ResolvedRegisterAccess &lhs,
    const ResolvedRegisterAccess &rhs)
{
    uint64_t count = std::max(lhs.count, rhs.count);
    size_t left = 0, right = 0;
    uint64_t leftOffset = 0, rightOffset = 0, lane = 0;
    while (lane < count) {
        const auto &a = lhs.segments[left];
        const auto &b = rhs.segments[right];
        uint64_t chunk = std::min(
            (lhs.count == 1) ? count - lane : a.count - leftOffset,
            (rhs.count == 1) ? count - lane : b.count - rightOffset);
        if (a.reg == b.reg) {
            int64_t startA = a.start + int64_t(leftOffset) * a.stride;
            int64_t startB = b.start + int64_t(rightOffset) * b.stride;
            llvm::DynamicAPInt distance =
                llvm::DynamicAPInt(startA) - llvm::DynamicAPInt(startB);
            llvm::DynamicAPInt step =
                llvm::DynamicAPInt((rhs.count == 1) ? 0 : b.stride)
                - llvm::DynamicAPInt((lhs.count == 1) ? 0 : a.stride);
            if (step == 0) {
                if (distance == 0) return true;
            } else if (distance % step == 0) {
                auto intersection = distance / step;
                if (intersection >= 0
                    && intersection < llvm::DynamicAPInt(int64_t(chunk)))
                    return true;
            }
        }
        lane += chunk;
        if (lhs.count != 1) {
            leftOffset += chunk;
            if (leftOffset == a.count) {
                ++left;
                leftOffset = 0;
            }
        }
        if (rhs.count != 1) {
            rightOffset += chunk;
            if (rightOffset == b.count) {
                ++right;
                rightOffset = 0;
            }
        }
    }
    return false;
}

static LogicalResult verifyRegisterOperands(Operation* op)
{
    SmallVector<ResolvedRegisterAccess> resolved;
    for (Value operand : op->getOperands()) {
        if (!llvm::isa<QRegType>(operand.getType())) continue;
        auto reference = resolveRegisterReference(operand);
        if (failed(reference))
            return op->emitOpError("cannot resolve register reference");
        resolved.push_back(std::move(*reference));
    }
    if (llvm::isa<BarrierOp>(op)) {
        if (resolved.empty())
            return op->emitOpError("requires at least one explicit operand");
        return success();
    }
    for (const auto &access : resolved)
        if (getRegisterSelfOverlap(access) == ReferenceOverlap::Overlapping)
            return op->emitOpError(
                "a logical register selection must not contain "
                "duplicate storage locations");
    std::optional<uint64_t> extent;
    bool measure = llvm::isa<MeasureOp>(op);
    for (const auto &access : resolved) {
        if (access.count == 1 && !measure) continue;
        if (extent && *extent != access.count)
            return op->emitOpError(
                "register selections must have equal lengths; only size-one "
                "references broadcast");
        extent = access.count;
    }
    if (!measure)
        for (size_t i = 0; i < resolved.size(); ++i)
            for (size_t j = 0; j < i; ++j)
                if (lanesProvablyOverlap(resolved[i], resolved[j]))
                    return op->emitOpError(
                        "gate operands must refer to distinct qubits in each "
                        "broadcast lane");
    return success();
}

} // namespace

Value SubviewOp::getViewSource() { return getSource(); }

FailureOr<int64_t> SubviewOp::getStaticSize()
{
    int64_t start = getStartAttr().getInt(), stop = getStopAttr().getInt(),
            stride = getStrideAttr().getInt();
    if (start < 0 || stop < 0 || stride == 0 || (start < stop && stride < 0)
        || (start > stop && stride > 0))
        return failure();
    uint64_t distance = start <= stop ? uint64_t(stop) - uint64_t(start)
                                      : uint64_t(start) - uint64_t(stop);
    // Unsigned subtraction represents abs(INT64_MIN) without signed overflow.
    uint64_t step =
        stride > 0 ? uint64_t(stride) : uint64_t(0) - uint64_t(stride);
    uint64_t count = distance / step;
    if (count >= uint64_t(std::numeric_limits<int64_t>::max()))
        return failure();
    return int64_t(count + 1);
}

LogicalResult SubviewOp::verify()
{
    if (getStrideAttr().getInt() == 0)
        return emitOpError("stride must be nonzero");
    int64_t extent = getRegisterSize(getSource().getType());
    if (getStartAttr().getInt() < 0 || getStopAttr().getInt() < 0
        || getStartAttr().getInt() >= extent
        || getStopAttr().getInt() >= extent)
        return emitOpError("selection is out of bounds");
    auto size = getStaticSize();
    if (failed(size))
        return emitOpError("range must be nonempty and fit int64");
    if (*size != getRegisterSize(getResult().getType()))
        return emitOpError("result extent must match range size");
    return success();
}

LogicalResult ConcatOp::verify()
{
    if (getInputs().empty()) return emitOpError("requires at least one input");
    int64_t extent = 0;
    for (Value input : getInputs()) {
        int64_t size = getRegisterSize(input.getType());
        if (size > std::numeric_limits<int64_t>::max() - extent)
            return emitOpError("concatenated extent overflows int64");
        extent += size;
    }
    if (extent != getRegisterSize(getResult().getType()))
        return emitOpError("result extent must equal the sum of input extents");
    auto reference = resolveRegisterReference(getResult());
    if (failed(reference))
        return emitOpError("cannot resolve register reference");
    if (getRegisterSelfOverlap(*reference) == ReferenceOverlap::Overlapping)
        return emitOpError(
            "concatenation contains duplicate storage locations");
    return success();
}

LogicalResult HOp::verify() { return verifyRegisterOperands(*this); }
LogicalResult XOp::verify() { return verifyRegisterOperands(*this); }
LogicalResult ZOp::verify() { return verifyRegisterOperands(*this); }
LogicalResult YOp::verify() { return verifyRegisterOperands(*this); }
LogicalResult SOp::verify() { return verifyRegisterOperands(*this); }
LogicalResult SXOp::verify() { return verifyRegisterOperands(*this); }
LogicalResult SdgOp::verify() { return verifyRegisterOperands(*this); }
LogicalResult TOp::verify() { return verifyRegisterOperands(*this); }
LogicalResult TdgOp::verify() { return verifyRegisterOperands(*this); }
LogicalResult IdOp::verify() { return verifyRegisterOperands(*this); }
LogicalResult CNOTOp::verify() { return verifyRegisterOperands(*this); }
LogicalResult CZOp::verify() { return verifyRegisterOperands(*this); }
LogicalResult SwapOp::verify() { return verifyRegisterOperands(*this); }
LogicalResult RxOp::verify() { return verifyRegisterOperands(*this); }
LogicalResult RzOp::verify() { return verifyRegisterOperands(*this); }
LogicalResult RyOp::verify() { return verifyRegisterOperands(*this); }
LogicalResult PhaseOp::verify() { return verifyRegisterOperands(*this); }
LogicalResult U3Op::verify() { return verifyRegisterOperands(*this); }
LogicalResult U2Op::verify() { return verifyRegisterOperands(*this); }
LogicalResult U1Op::verify() { return verifyRegisterOperands(*this); }
LogicalResult CRzOp::verify() { return verifyRegisterOperands(*this); }
LogicalResult CRyOp::verify() { return verifyRegisterOperands(*this); }
LogicalResult CU1Op::verify() { return verifyRegisterOperands(*this); }
LogicalResult CCXOp::verify() { return verifyRegisterOperands(*this); }
LogicalResult CSwapOp::verify() { return verifyRegisterOperands(*this); }
LogicalResult BarrierOp::verify() { return verifyRegisterOperands(*this); }
LogicalResult MeasureOp::verify()
{
    if (failed(verifyRegisterOperands(*this))) return failure();
    if (getMeasurement().getType().getSize() != getInput().getType().getSize())
        return emitOpError("measurement extent must match input extent");
    return success();
}
LogicalResult ResetOp::verify() { return verifyRegisterOperands(*this); }

void CtrlOp::build(
    OpBuilder &builder,
    OperationState &state,
    ValueRange controls,
    ValueRange targets)
{
    state.addOperands(controls);
    state.addOperands(targets);
    state.addAttribute(
        "operandSegmentSizes",
        builder.getDenseI32ArrayAttr(
            {static_cast<int32_t>(controls.size()),
             static_cast<int32_t>(targets.size())}));
    Region* region = state.addRegion();
    Block* block = new Block;
    region->push_back(block);
    for (Value target : targets)
        block->addArgument(target.getType(), target.getLoc());
    ensureTerminator(*region, builder, state.location);
}

LogicalResult CtrlOp::verify()
{
    if (getControls().empty())
        return emitOpError("requires at least one control");
    SmallVector<ResolvedRegisterAccess> controls;
    for (Value value : getControls()) {
        if (llvm::cast<QRegType>(value.getType()).getSize() != 1)
            return emitOpError("each control must select one qubit");
        auto reference = resolveRegisterReference(value);
        if (failed(reference)) return emitOpError("cannot resolve control");
        for (const auto &previous : controls)
            if (getRegisterOverlap(previous, *reference)
                == ReferenceOverlap::Overlapping)
                return emitOpError("controls must refer to distinct qubits");
        controls.push_back(std::move(*reference));
    }
    if (getBody().empty()) return emitOpError("requires a non-empty body");
    if (getTargets().size() != getBody().front().getNumArguments())
        return emitOpError("requires one target per body argument");
    SmallVector<ResolvedRegisterAccess> targetSelections;
    for (auto [argument, target] :
         llvm::zip_equal(getBody().front().getArguments(), getTargets())) {
        if (!llvm::isa<QRegType>(argument.getType())
            || argument.getType() != target.getType())
            return emitOpError("target types must match their body arguments");
        auto selection = resolveRegisterReference(target);
        if (failed(selection)) return emitOpError("cannot resolve target");
        if (getRegisterSelfOverlap(*selection) == ReferenceOverlap::Overlapping)
            return emitOpError(
                "target selection contains duplicate storage locations");
        for (const auto &control : controls)
            if (getRegisterOverlap(control, *selection)
                == ReferenceOverlap::Overlapping)
                return emitOpError(
                    "controls and targets must refer to distinct qubits");
        for (const auto &previous : targetSelections)
            if (getRegisterOverlap(previous, *selection)
                == ReferenceOverlap::Overlapping)
                return emitOpError(
                    "target arguments must refer to distinct qubits");
        targetSelections.push_back(std::move(*selection));
    }
    return success();
}

LogicalResult CtrlOp::verifyRegions()
{
    auto walk = getBody().walk([&](Operation* op) {
        if (llvm::isa<MeasureOp, ResetOp, AllocOp, DeallocOp>(op)) {
            op->emitOpError(
                "nonunitary operation is not allowed in qillr.ctrl");
            return WalkResult::interrupt();
        }
        for (Value operand : op->getOperands())
            if (llvm::isa<QRegType>(operand.getType())
                && !getBody().isAncestor(operand.getParentRegion())) {
                op->emitOpError(
                    "qubits must be passed through qillr.ctrl body arguments");
                return WalkResult::interrupt();
            }
        return WalkResult::advance();
    });
    return failure(walk.wasInterrupted());
}

void BroadcastOp::build(
    OpBuilder &builder,
    OperationState &state,
    ValueRange inputs,
    AffineMap accessMap)
{
    state.addOperands(inputs);
    state.addAttribute("access_map", AffineMapAttr::get(accessMap));
    Block* block = new Block;
    state.addRegion()->push_back(block);
    auto type = QRegType::get(builder.getContext(), 1);
    for (Value input : inputs) block->addArgument(type, input.getLoc());
    ensureTerminator(*state.regions.back(), builder, state.location);
}

int64_t BroadcastOp::getNumLanes()
{
    for (auto [input, expr] :
         llvm::zip_equal(getInputs(), getAccessMap().getResults()))
        if (llvm::isa<AffineDimExpr>(expr))
            return llvm::cast<QRegType>(input.getType()).getSize();
    return 1;
}

LogicalResult BroadcastOp::verify()
{
    if (getInputs().empty()) return emitOpError("requires at least one input");
    AffineMap map = getAccessMap();
    if (map.getNumDims() != 1 || map.getNumSymbols() != 0)
        return emitOpError(
            "access map requires one lane dimension and no symbols");
    if (map.getNumResults() != getInputs().size())
        return emitOpError("requires one access map result per input");
    std::optional<int64_t> lanes;
    for (auto [input, expr] : llvm::zip_equal(getInputs(), map.getResults())) {
        int64_t extent = llvm::cast<QRegType>(input.getType()).getSize();
        if (llvm::isa<AffineDimExpr>(expr)) {
            if (lanes && *lanes != extent)
                return emitOpError("lane-selected input extents must match");
            lanes = extent;
        } else if (auto constant = llvm::dyn_cast<AffineConstantExpr>(expr)) {
            if (constant.getValue() < 0 || constant.getValue() >= extent)
                return emitOpError("constant access is out of bounds");
        } else {
            return emitOpError(
                "access map results must be the lane dimension or constant "
                "indices");
        }
    }
    if (getBody().empty()) return emitOpError("requires a non-empty body");
    Block &block = getBodyBlock();
    if (block.getNumArguments() != getInputs().size())
        return emitOpError("requires one body argument per input");
    for (BlockArgument argument : block.getArguments())
        if (argument.getType() != QRegType::get(getContext(), 1))
            return emitOpError("body arguments must have type !qillr.qreg<1>");
    return success();
}

LogicalResult BroadcastOp::verifyRegions()
{
    auto walk = getBody().walk([&](Operation* op) {
        if (llvm::isa<MeasureOp, ResetOp, AllocOp, DeallocOp>(op)) {
            op->emitOpError(
                "nonunitary operation is not allowed in qillr.broadcast");
            return WalkResult::interrupt();
        }
        for (Value operand : op->getOperands())
            if (llvm::isa<QRegType>(operand.getType())
                && !getBody().isAncestor(operand.getParentRegion())) {
                op->emitOpError(
                    "register references must be passed through "
                    "qillr.broadcast body arguments");
                return WalkResult::interrupt();
            }
        return WalkResult::advance();
    });
    return failure(walk.wasInterrupted());
}

//=----------------------------------------------------------------------===//
// GateCallOp
//===----------------------------------------------------------------------===//

LogicalResult GateCallOp::verifySymbolUses(SymbolTableCollection &symbolTable)
{
    auto gateNameAttr = (*this)->getAttrOfType<FlatSymbolRefAttr>("callee");
    if (!gateNameAttr)
        return emitOpError("requires a 'callee' symbol reference attribute");

    GateOp gate =
        symbolTable.lookupNearestSymbolFrom<GateOp>(*this, gateNameAttr);
    if (!gate)
        return emitOpError() << "'" << gateNameAttr.getValue()
                             << "' does not reference a valid function";

    auto inputs = gate.getFunctionType().getInputs();
    if (getNumOperands() != inputs.size())
        return emitOpError("operand count does not match the gate signature");
    SmallVector<ResolvedRegisterAccess> quantumArguments;
    for (auto [i, operand, input] : llvm::enumerate(getOperands(), inputs)) {
        if (operand.getType() != input)
            return emitOpError() << "argument " << i
                                 << " type does not match the gate signature";
        if (llvm::isa<QRegType>(input)) {
            auto resolved = resolveRegisterReference(operand);
            if (failed(resolved))
                return emitOpError("cannot resolve gate argument");
            if (getRegisterSelfOverlap(*resolved)
                == ReferenceOverlap::Overlapping)
                return emitOpError(
                    "gate argument contains duplicate storage locations");
            for (const auto &previous : quantumArguments)
                if (getRegisterOverlap(previous, *resolved)
                    == ReferenceOverlap::Overlapping)
                    return emitOpError(
                        "gate arguments must refer to distinct qubits");
            quantumArguments.push_back(std::move(*resolved));
        }
    }

    return success();
}

// QILLR gates do not return values
FunctionType GateCallOp::getCalleeType()
{ return FunctionType::get(getContext(), getOperandTypes(), {}); }

LogicalResult GateOp::verify()
{
    if (getFunctionType().getNumResults() != 0)
        return emitOpError("QILLR gates must have a void signature");
    return success();
}

//===----------------------------------------------------------------------===//
// GateOp
//===----------------------------------------------------------------------===//

GateOp GateOp::create(
    Location location,
    StringRef name,
    FunctionType type,
    ArrayRef<NamedAttribute> attrs)
{
    OpBuilder builder(location->getContext());
    OperationState state(location, getOperationName());
    GateOp::build(builder, state, name, type, attrs);
    return cast<GateOp>(Operation::create(state));
}

void GateOp::build(
    OpBuilder &builder,
    OperationState &state,
    StringRef name,
    FunctionType type,
    ArrayRef<NamedAttribute> attrs,
    ArrayRef<DictionaryAttr> argAttrs)
{
    state.addAttribute(
        SymbolTable::getSymbolAttrName(),
        builder.getStringAttr(name));
    state.addAttribute(
        getFunctionTypeAttrName(state.name),
        TypeAttr::get(type));
    state.attributes.append(attrs.begin(), attrs.end());
    state.addRegion();

    if (argAttrs.empty()) return;
    assert(type.getNumInputs() == argAttrs.size());
    // call_interface_impl
    call_interface_impl::addArgAndResultAttrs(
        builder,
        state,
        argAttrs,
        /*resultAttrs=*/{},
        getArgAttrsAttrName(state.name),
        getResAttrsAttrName(state.name));
}

void QILLRDialect::registerOps()
{
    addOperations<
#define GET_OP_LIST
#include "quantum-mlir/Dialect/QILLR/IR/QILLROps.cpp.inc"
        >();
    addInterfaces<QILLRInlinerInterface>();
}

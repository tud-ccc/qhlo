//===- StatePromotionModels.cpp - QILLR to Quantum state models -----------===//
#include "quantum-mlir/Conversion/QILLRToQuantum/StatePromotionModels.h"

#include "mlir/Dialect/Func/IR/FuncOps.h"
#include "mlir/IR/DialectRegistry.h"
#include "quantum-mlir/Conversion/QILLRToQuantum/QILLRToQuantum.h"
#include "quantum-mlir/Dialect/QILLR/IR/QILLRAccess.h"
#include "quantum-mlir/Dialect/QILLR/IR/QILLROps.h"
#include "quantum-mlir/Dialect/QPU/IR/QPUOps.h"
#include "quantum-mlir/Dialect/Quantum/IR/QuantumOps.h"

#include "llvm/ADT/STLExtras.h"

namespace mlir {
namespace qillr {
namespace {
static bool isReference(Type type)
{ return isa<qillr::QRegType, qillr::RRegType>(type); }

static bool hasClassicalSignature(FunctionType type)
{
    return llvm::none_of(type.getInputs(), isReference)
           && llvm::none_of(type.getResults(), isReference);
}

/// Callable signatures and region state flow remain unchanged in this subset.
static bool isSupportedScope(Operation* op)
{
    Operation* parent = op->getParentOp();
    if (auto function = dyn_cast<func::FuncOp>(parent))
        return function.getBody().hasOneBlock()
               && hasClassicalSignature(function.getFunctionType());
    if (auto circuit = dyn_cast<qpu::CircuitOp>(parent))
        return circuit.getBody().hasOneBlock()
               && hasClassicalSignature(circuit.getFunctionType());
    return false;
}

static StringRef getScopeUnsupportedReason(Operation* op)
{
    if (!isSupportedScope(op))
        return "requires a straight-line function or circuit body";
    return {};
}

struct AllocModel : state_promotion::StateRootOpInterface::
                        ExternalModel<AllocModel, AllocOp> {
    state_promotion::StateRoot getStateRoot(Operation* op) const
    {
        Value reference = cast<AllocOp>(op).getResult();
        return {reference, cast<QRegType>(reference.getType()).getSize()};
    }
    StringRef getPromotionUnsupportedReason(Operation* op) const
    { return getScopeUnsupportedReason(op); }
};

template<typename Op>
struct ReferenceModel : state_promotion::StateReferenceOpInterface::
                            ExternalModel<ReferenceModel<Op>, Op> {
    FailureOr<state_promotion::StateReference>
    resolveStateReference(Operation* op, Value reference) const
    {
        assert(reference.getDefiningOp() == op);
        auto resolved = resolveRegisterReference(reference);
        if (failed(resolved)) return failure();
        state_promotion::StateReference result;
        result.count = resolved->count;
        result.hasUnknownProvenance = resolved->hasUnknownProvenance;
        result.hasDistinctLocations =
            getRegisterSelfOverlap(*resolved) == ReferenceOverlap::Disjoint;
        for (auto segment : resolved->segments)
            result.segments.push_back(
                {segment.reg, segment.start, segment.stride, segment.count});
        return result;
    }
    StringRef getPromotionUnsupportedReason(Operation* op) const
    {
        if (!isa<QRegType>(op->getResult(0).getType()))
            return "requires a quantum reference";
        return getScopeUnsupportedReason(op);
    }
};

static SmallVector<state_promotion::StateAccess>
getQuantumAccesses(Operation* op)
{
    SmallVector<state_promotion::StateAccess> accesses;
    for (Value operand : op->getOperands()) {
        if (!isa<QRegType>(operand.getType())) break;
        accesses.push_back(
            {operand, state_promotion::StateAccessKind::Transition});
    }
    return accesses;
}

template<typename SourceOp, typename TargetOp>
struct PrimitiveModel
        : state_promotion::StateAccessOpInterface::
              ExternalModel<PrimitiveModel<SourceOp, TargetOp>, SourceOp> {
    SmallVector<state_promotion::StateAccess>
    getStateAccesses(Operation* op) const
    { return getQuantumAccesses(op); }
    StringRef getPromotionUnsupportedReason(Operation* op) const
    {
        if (auto reason = getScopeUnsupportedReason(op); !reason.empty())
            return reason;
        auto accesses = getStateAccesses(op);
        Type firstType = accesses.front().reference.getType();
        if (llvm::any_of(accesses, [&](state_promotion::StateAccess access) {
                return access.reference.getType() != firstType;
            }))
            return "requires matching primitive operand extents; broadcasting "
                   "is unsupported";
        return {};
    }
    SmallVector<Value> rewriteWithStates(
        Operation* op,
        ValueRange states,
        ValueRange remappedOperands,
        ConversionPatternRewriter &rewriter) const
    {
        assert(states.size() == getStateAccesses(op).size());
        SmallVector<Value> operands(states);
        llvm::append_range(
            operands,
            remappedOperands.drop_front(states.size()));
        auto convertedOp = TargetOp::create(
            rewriter,
            op->getLoc(),
            states.getTypes(),
            operands,
            op->getAttrs());
        return SmallVector<Value>(convertedOp->getResults());
    }
};

struct BarrierModel : state_promotion::StateAccessOpInterface::
                          ExternalModel<BarrierModel, BarrierOp> {
    SmallVector<state_promotion::StateAccess>
    getStateAccesses(Operation* op) const
    { return getQuantumAccesses(op); }
    state_promotion::StateOverlapPolicy getStateOverlapPolicy(Operation*) const
    { return state_promotion::StateOverlapPolicy::Union; }
    StringRef getPromotionUnsupportedReason(Operation* op) const
    { return getScopeUnsupportedReason(op); }
    SmallVector<Value> rewriteWithStates(
        Operation* op,
        ValueRange states,
        ValueRange,
        ConversionPatternRewriter &rewriter) const
    {
        auto convertedOp = quantum::BarrierOp::create(
            rewriter,
            op->getLoc(),
            states.getTypes(),
            states,
            op->getAttrs());
        return SmallVector<Value>(convertedOp.getResults());
    }
};

struct DeallocModel : state_promotion::StateAccessOpInterface::
                          ExternalModel<DeallocModel, DeallocOp> {
    SmallVector<state_promotion::StateAccess>
    getStateAccesses(Operation* op) const
    {
        return {
            {cast<DeallocOp>(op).getInput(),
             state_promotion::StateAccessKind::LifetimeEnd}
        };
    }
    StringRef getPromotionUnsupportedReason(Operation* op) const
    { return getScopeUnsupportedReason(op); }
    SmallVector<Value> rewriteWithStates(
        Operation* op,
        ValueRange states,
        ValueRange,
        ConversionPatternRewriter &rewriter) const
    {
        assert(states.size() == 1);
        auto release =
            quantum::DeallocOp::create(rewriter, op->getLoc(), states.front());
        release->setAttrs(op->getAttrs());
        return {};
    }
};
} // namespace

Type QuantumStatePromotionPolicy::getStateType(
    Type referenceType,
    int64_t extent) const
{
    assert(isa<QRegType>(referenceType));
    return quantum::QubitType::get(referenceType.getContext(), extent);
}

Value QuantumStatePromotionPolicy::createInitialState(
    state_promotion::StateRoot root,
    ConversionPatternRewriter &rewriter) const
{
    Operation* source = root.reference.getDefiningOp();
    auto allocation = quantum::AllocOp::create(
        rewriter,
        source->getLoc(),
        getStateType(root.reference.getType(), root.extent));
    allocation->setAttrs(source->getAttrs());
    return allocation.getResult();
}

SmallVector<Value> QuantumStatePromotionPolicy::split(
    Location loc,
    Value input,
    ArrayRef<int64_t> counts,
    ConversionPatternRewriter &rewriter) const
{
    if (counts.size() == 1) return {input};
    SmallVector<Type> types;
    for (int64_t count : counts)
        types.push_back(quantum::QubitType::get(rewriter.getContext(), count));
    auto split = quantum::SplitOp::create(rewriter, loc, types, input);
    return SmallVector<Value>(split.getResults());
}

Value QuantumStatePromotionPolicy::merge(
    Location loc,
    Type type,
    ValueRange inputs,
    ConversionPatternRewriter &rewriter) const
{
    if (inputs.size() == 1) return inputs.front();
    return quantum::MergeOp::create(rewriter, loc, type, inputs).getResult();
}

void registerStatePromotionModels(DialectRegistry &registry)
{
    registry.addExtension(+[](MLIRContext* context, QILLRDialect*) {
        AllocOp::attachInterface<AllocModel>(*context);
        SubviewOp::attachInterface<ReferenceModel<SubviewOp>>(*context);
        ConcatOp::attachInterface<ReferenceModel<ConcatOp>>(*context);
        DeallocOp::attachInterface<DeallocModel>(*context);
        BarrierOp::attachInterface<BarrierModel>(*context);
        CNOTOp::attachInterface<PrimitiveModel<CNOTOp, quantum::CNOTOp>>(
            *context);
        CZOp::attachInterface<PrimitiveModel<CZOp, quantum::CZOp>>(*context);
        SwapOp::attachInterface<PrimitiveModel<SwapOp, quantum::SWAPOp>>(
            *context);
        CRzOp::attachInterface<PrimitiveModel<CRzOp, quantum::CRzOp>>(*context);
        CRyOp::attachInterface<PrimitiveModel<CRyOp, quantum::CRyOp>>(*context);
        CU1Op::attachInterface<PrimitiveModel<CU1Op, quantum::CU1Op>>(*context);
        CCXOp::attachInterface<PrimitiveModel<CCXOp, quantum::CCXOp>>(*context);
        CSwapOp::attachInterface<PrimitiveModel<CSwapOp, quantum::CSWAPOp>>(
            *context);
        HOp::attachInterface<PrimitiveModel<HOp, quantum::HOp>>(*context);
        XOp::attachInterface<PrimitiveModel<XOp, quantum::XOp>>(*context);
        YOp::attachInterface<PrimitiveModel<YOp, quantum::YOp>>(*context);
        ZOp::attachInterface<PrimitiveModel<ZOp, quantum::ZOp>>(*context);
        SOp::attachInterface<PrimitiveModel<SOp, quantum::SOp>>(*context);
        SXOp::attachInterface<PrimitiveModel<SXOp, quantum::SXOp>>(*context);
        SdgOp::attachInterface<PrimitiveModel<SdgOp, quantum::SdgOp>>(*context);
        TOp::attachInterface<PrimitiveModel<TOp, quantum::TOp>>(*context);
        TdgOp::attachInterface<PrimitiveModel<TdgOp, quantum::TdgOp>>(*context);
        IdOp::attachInterface<PrimitiveModel<IdOp, quantum::IdOp>>(*context);
        RxOp::attachInterface<PrimitiveModel<RxOp, quantum::RxOp>>(*context);
        RyOp::attachInterface<PrimitiveModel<RyOp, quantum::RyOp>>(*context);
        RzOp::attachInterface<PrimitiveModel<RzOp, quantum::RzOp>>(*context);
        PhaseOp::attachInterface<PrimitiveModel<PhaseOp, quantum::PhaseOp>>(
            *context);
        U1Op::attachInterface<PrimitiveModel<U1Op, quantum::U1Op>>(*context);
        U2Op::attachInterface<PrimitiveModel<U2Op, quantum::U2Op>>(*context);
        U3Op::attachInterface<PrimitiveModel<U3Op, quantum::U3Op>>(*context);
        ResetOp::attachInterface<PrimitiveModel<ResetOp, quantum::ResetOp>>(
            *context);
    });
}
} // namespace qillr
} // namespace mlir

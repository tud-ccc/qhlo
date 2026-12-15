//===- StatePromotionModels.cpp - QILLR to Quantum state models -----------===//
#include "StatePromotionModels.h"

#include "mlir/IR/DialectRegistry.h"
#include "mlir/Transforms/DialectConversion.h"
#include "quantum-mlir/Conversion/QILLRToQuantum/QILLRToQuantum.h"
#include "quantum-mlir/Conversion/QILLRToQuantum/StatePromotionUtils.h"
#include "quantum-mlir/Dialect/QILLR/IR/QILLRAccess.h"
#include "quantum-mlir/Dialect/QILLR/IR/QILLROps.h"
#include "quantum-mlir/Dialect/Quantum/IR/QuantumOps.h"

#include "llvm/ADT/STLExtras.h"

namespace mlir {
namespace qillr {
namespace {
/// Describes owned QILLR storage for target-specific initial-state
/// construction.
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

/// Resolves a QILLR view into ordered storage segments without reading state.
///
/// Views retain storage identity across updates. The driver looks up the latest
/// contents when an access is promoted, rather than when a view is constructed.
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

/// Lifts a primitive using jointly materialized, disjoint quantum operands.
///
/// Quantum operands form a prefix; trailing classical operands and attributes
/// are forwarded. Matching extents are required because broadcasting is not
/// expanded by this model.
template<typename SourceOp, typename TargetOp>
struct PrimitiveModel
        : state_promotion::StateAccessOpInterface::
              ExternalModel<PrimitiveModel<SourceOp, TargetOp>, SourceOp> {
    SmallVector<state_promotion::StateAccess>
    getStateAccesses(Operation* op) const
    { return getQuantumStateAccesses(op); }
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
    state_promotion::StateAccessRewrite rewriteWithStates(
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
        return {SmallVector<Value>(convertedOp->getResults()), {}};
    }
};

/// Lifts a barrier over the union of its selected quantum locations.
///
/// Overlapping aliases contribute each state piece once, preserving linearity.
struct BarrierModel : state_promotion::StateAccessOpInterface::
                          ExternalModel<BarrierModel, BarrierOp> {
    SmallVector<state_promotion::StateAccess>
    getStateAccesses(Operation* op) const
    { return getQuantumStateAccesses(op); }
    state_promotion::StateOverlapPolicy getStateOverlapPolicy(Operation*) const
    { return state_promotion::StateOverlapPolicy::Union; }
    StringRef getPromotionUnsupportedReason(Operation* op) const
    { return getScopeUnsupportedReason(op); }
    state_promotion::StateAccessRewrite rewriteWithStates(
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
        return {SmallVector<Value>(convertedOp.getResults()), {}};
    }
};

/// Separates a measurement's successor state from its immutable SSA outcome.
struct MeasureModel : state_promotion::StateAccessOpInterface::
                          ExternalModel<MeasureModel, MeasureOp> {
    SmallVector<state_promotion::StateAccess>
    getStateAccesses(Operation* op) const
    { return getQuantumStateAccesses(op); }
    StringRef getPromotionUnsupportedReason(Operation* op) const
    { return getScopeUnsupportedReason(op); }
    state_promotion::StateAccessRewrite rewriteWithStates(
        Operation* op,
        ValueRange states,
        ValueRange,
        ConversionPatternRewriter &rewriter) const
    {
        auto source = cast<MeasureOp>(op);
        auto measured = quantum::MeasureOp::create(
            rewriter,
            source.getLoc(),
            source.getMeasurement().getType(),
            states.front().getType(),
            states.front());
        measured->setAttrs(source->getAttrs());
        return {{measured.getResult()}, {measured.getMeasurement()}};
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
    state_promotion::StateAccessRewrite rewriteWithStates(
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

void registerStatePromotionModels(DialectRegistry &registry)
{
    registerGateStatePromotionModels(registry);
    registerSCFStatePromotionModels(registry);
    registry.addExtension(+[](MLIRContext* context, QILLRDialect*) {
        AllocOp::attachInterface<AllocModel>(*context);
        SubviewOp::attachInterface<ReferenceModel<SubviewOp>>(*context);
        ConcatOp::attachInterface<ReferenceModel<ConcatOp>>(*context);
        DeallocOp::attachInterface<DeallocModel>(*context);
        MeasureOp::attachInterface<MeasureModel>(*context);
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

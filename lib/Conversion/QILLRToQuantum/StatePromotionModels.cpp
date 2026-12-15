//===- StatePromotionModels.cpp - QILLR to Quantum state models -----------===//
#include "quantum-mlir/Conversion/QILLRToQuantum/StatePromotionModels.h"

#include "mlir/Dialect/Func/IR/FuncOps.h"
#include "mlir/Dialect/SCF/IR/SCF.h"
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
static bool isReference(Type type) { return isa<qillr::QRegType>(type); }

static bool hasClassicalSignature(FunctionType type)
{
    return llvm::none_of(type.getInputs(), isReference)
           && llvm::none_of(type.getResults(), isReference);
}

/// State accesses remain local to one straight-line construction environment.
static bool isSupportedScope(Operation* op)
{
    Operation* parent = op->getParentOp();
    if (isa<scf::IfOp, scf::ForOp, scf::WhileOp, scf::IndexSwitchOp>(parent))
        return op->getParentRegion()->hasOneBlock();
    if (auto function = dyn_cast<func::FuncOp>(parent))
        return function.getBody().hasOneBlock()
               && hasClassicalSignature(function.getFunctionType());
    if (auto circuit = dyn_cast<qpu::CircuitOp>(parent))
        return circuit.getBody().hasOneBlock()
               && hasClassicalSignature(circuit.getFunctionType());
    if (auto gate = dyn_cast<GateOp>(parent))
        return gate.getBody().hasOneBlock();
    if (auto controlled = dyn_cast<CtrlOp>(parent))
        return controlled.getBody().hasOneBlock();
    if (auto gate = dyn_cast<quantum::GateOp>(parent))
        return gate.getBody().hasOneBlock();
    if (auto controlled = dyn_cast<quantum::CtrlOp>(parent))
        return controlled.getBody().hasOneBlock();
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

struct BarrierModel : state_promotion::StateAccessOpInterface::
                          ExternalModel<BarrierModel, BarrierOp> {
    SmallVector<state_promotion::StateAccess>
    getStateAccesses(Operation* op) const
    { return getQuantumAccesses(op); }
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

/// Calls retain source argument positions; quantum references need not form a
/// prefix as they do for primitive operations.
struct CallModel : state_promotion::StateAccessOpInterface::
                       ExternalModel<CallModel, GateCallOp> {
    SmallVector<state_promotion::StateAccess>
    getStateAccesses(Operation* op) const
    {
        SmallVector<state_promotion::StateAccess> accesses;
        for (Value operand : op->getOperands())
            if (isa<QRegType>(operand.getType()))
                accesses.push_back(
                    {operand, state_promotion::StateAccessKind::Transition});
        return accesses;
    }
    StringRef getPromotionUnsupportedReason(Operation* op) const
    { return getScopeUnsupportedReason(op); }
    state_promotion::StateAccessRewrite rewriteWithStates(
        Operation* op,
        ValueRange states,
        ValueRange remappedOperands,
        ConversionPatternRewriter &rewriter) const
    {
        SmallVector<Value> operands;
        unsigned quantumIndex = 0;
        for (auto [source, remapped] :
             llvm::zip_equal(op->getOperands(), remappedOperands))
            operands.push_back(
                isa<QRegType>(source.getType()) ? states[quantumIndex++]
                                                : remapped);
        NamedAttrList attrs(op->getAttrs());
        attrs.erase("res_attrs");
        auto call = quantum::GateCallOp::create(
            rewriter,
            op->getLoc(),
            states.getTypes(),
            operands,
            attrs.getAttrs());
        return {SmallVector<Value>(call.getResults()), {}};
    }
};

static SmallVector<state_promotion::StateRoot>
getQuantumEntryRoots(Block &block)
{
    SmallVector<state_promotion::StateRoot> roots;
    for (BlockArgument argument : block.getArguments())
        if (auto type = dyn_cast<QRegType>(argument.getType()))
            roots.push_back({argument, type.getSize()});
    return roots;
}

/// Keep source quantum references as temporary trailing arguments. Classical
/// arguments map directly to their target positions, and new quantum arguments
/// carry state. Region-local cleanup removes the references before returning.
static SmallVector<state_promotion::StateBinding>
bindRegionArguments(Block &source, ConversionPatternRewriter &rewriter)
{
    TypeConverter::SignatureConversion signature(source.getNumArguments());
    SmallVector<std::pair<unsigned, int64_t>> quantumArguments;
    for (BlockArgument argument : source.getArguments()) {
        if (auto type = dyn_cast<QRegType>(argument.getType())) {
            signature.addInputs(
                ArrayRef<Type>{quantum::QubitType::get(
                    rewriter.getContext(),
                    type.getSize())});
            quantumArguments.emplace_back(
                argument.getArgNumber(),
                type.getSize());
        } else {
            signature.addInputs(
                argument.getArgNumber(),
                ArrayRef<Type>{argument.getType()});
        }
    }
    unsigned originalCount = source.getNumArguments();
    for (auto [index, extent] : quantumArguments)
        signature.addInputs(
            index,
            ArrayRef<Type>{source.getArgument(index).getType()});
    Block* body = rewriter.applySignatureConversion(&source, signature);
    SmallVector<state_promotion::StateBinding> bindings;
    for (auto [ordinal, entry] : llvm::enumerate(quantumArguments))
        bindings.push_back({
            {body->getArgument(originalCount + ordinal), entry.second},
            body->getArgument(entry.first)
        });
    return bindings;
}

struct GateRegionModel : state_promotion::StateRegionOpInterface::
                             ExternalModel<GateRegionModel, GateOp> {
    SmallVector<state_promotion::StateRoot>
    getEntryStateRoots(Operation*, Region &region) const
    { return getQuantumEntryRoots(region.front()); }
    StringRef getPromotionUnsupportedReason(Operation* op) const
    {
        auto gate = cast<GateOp>(op);
        if (!gate.getBody().hasOneBlock())
            return "requires a single-block gate body";
        return {};
    }
    state_promotion::StateRegionSetup setupStateRegion(
        Operation* op,
        ValueRange,
        ValueRange,
        ConversionPatternRewriter &rewriter) const
    {
        auto gate = cast<GateOp>(op);
        SmallVector<Type> inputs, results;
        for (Type type : gate.getFunctionType().getInputs())
            if (auto reference = dyn_cast<QRegType>(type)) {
                Type state = quantum::QubitType::get(
                    rewriter.getContext(),
                    reference.getSize());
                inputs.push_back(state);
                results.push_back(state);
            } else
                inputs.push_back(type);
        NamedAttrList attrs(op->getAttrs());
        attrs.erase("sym_name");
        attrs.erase("function_type");
        attrs.erase("res_attrs");
        auto converted = quantum::GateOp::create(
            rewriter,
            op->getLoc(),
            gate.getSymName(),
            rewriter.getFunctionType(inputs, results),
            attrs.getAttrs());
        rewriter.inlineRegionBefore(
            gate.getBody(),
            converted.getBody(),
            converted.getBody().end());
        auto bindings =
            bindRegionArguments(converted.getBody().front(), rewriter);
        return {
            converted.getOperation(),
            {{&converted.getBody(), std::move(bindings)}}};
    }
    state_promotion::StateAccessRewrite finalizeStateRegion(
        Operation*,
        Operation* converted,
        ArrayRef<state_promotion::StateRegionExit> exits,
        ConversionPatternRewriter &rewriter) const
    {
        ValueRange outgoing = exits.front().states;
        Operation* terminator = converted->getRegion(0).front().getTerminator();
        rewriter.setInsertionPoint(terminator);
        quantum::ReturnOp::create(rewriter, terminator->getLoc(), outgoing);
        rewriter.eraseOp(terminator);
        return {};
    }
    void cleanupStateRegion(
        Operation*,
        Operation* converted,
        ConversionPatternRewriter &rewriter) const
    { cleanupQuantumStateRegions(converted, rewriter); }
};

struct ControlAccessModel : state_promotion::StateAccessOpInterface::
                                ExternalModel<ControlAccessModel, CtrlOp> {
    SmallVector<state_promotion::StateAccess>
    getStateAccesses(Operation* op) const
    { return getQuantumAccesses(op); }
    StringRef getPromotionUnsupportedReason(Operation* op) const
    { return getScopeUnsupportedReason(op); }
};

struct ControlRegionModel : state_promotion::StateRegionOpInterface::
                                ExternalModel<ControlRegionModel, CtrlOp> {
    SmallVector<state_promotion::StateRoot>
    getEntryStateRoots(Operation*, Region &region) const
    { return getQuantumEntryRoots(region.front()); }
    StringRef getPromotionUnsupportedReason(Operation* op) const
    { return getScopeUnsupportedReason(op); }
    state_promotion::StateRegionSetup setupStateRegion(
        Operation* op,
        ValueRange states,
        ValueRange,
        ConversionPatternRewriter &rewriter) const
    {
        auto controlled = cast<CtrlOp>(op);
        NamedAttrList attrs(op->getAttrs());
        attrs.erase("operandSegmentSizes");
        attrs.set(
            "nctrls",
            rewriter.getIndexAttr(controlled.getControls().size()));
        auto converted = quantum::CtrlOp::create(
            rewriter,
            op->getLoc(),
            states.getTypes(),
            states,
            attrs.getAttrs());
        rewriter.inlineRegionBefore(
            controlled.getBody(),
            converted.getBody(),
            converted.getBody().end());
        auto bindings =
            bindRegionArguments(converted.getBody().front(), rewriter);
        return {
            converted.getOperation(),
            {{&converted.getBody(), std::move(bindings)}}};
    }
    state_promotion::StateAccessRewrite finalizeStateRegion(
        Operation*,
        Operation* converted,
        ArrayRef<state_promotion::StateRegionExit> exits,
        ConversionPatternRewriter &rewriter) const
    {
        ValueRange outgoing = exits.front().states;
        Operation* terminator = converted->getRegion(0).front().getTerminator();
        rewriter.setInsertionPoint(terminator);
        quantum::YieldOp::create(rewriter, terminator->getLoc(), outgoing);
        rewriter.eraseOp(terminator);
        return {SmallVector<Value>(converted->getResults()), {}};
    }
    void cleanupStateRegion(
        Operation*,
        Operation* converted,
        ConversionPatternRewriter &rewriter) const
    { cleanupQuantumStateRegions(converted, rewriter); }
};

struct MeasureModel : state_promotion::StateAccessOpInterface::
                          ExternalModel<MeasureModel, MeasureOp> {
    SmallVector<state_promotion::StateAccess>
    getStateAccesses(Operation* op) const
    { return getQuantumAccesses(op); }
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

/// All state consumers have been converted. Reverse block order erases the
/// remaining SSA reference DAG from users to definitions, including owned
/// roots. Nested region rewrites have already cleaned their own bodies.
void cleanupQuantumStateRegions(
    Operation* converted,
    ConversionPatternRewriter &rewriter)
{
    for (Region &region : converted->getRegions()) {
        if (region.empty()) continue;
        Block &body = region.front();
        for (Operation &op : llvm::make_early_inc_range(llvm::reverse(body))) {
            if (!isa<AllocOp, SubviewOp, ConcatOp>(op)) continue;
            assert(
                op.use_empty()
                && "source reference still has unconverted users");
            rewriter.eraseOp(&op);
        }
        TypeConverter::SignatureConversion signature(body.getNumArguments());
        for (BlockArgument argument : body.getArguments()) {
            if (isa<QRegType>(argument.getType())) {
                assert(
                    argument.use_empty()
                    && "borrowed reference still has users");
                continue;
            }
            signature.addInputs(
                argument.getArgNumber(),
                ArrayRef<Type>{argument.getType()});
        }
        rewriter.applySignatureConversion(&body, signature);
    }
}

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
    registerSCFStatePromotionModels(registry);
    registry.addExtension(+[](MLIRContext* context, QILLRDialect*) {
        AllocOp::attachInterface<AllocModel>(*context);
        GateOp::attachInterface<GateRegionModel>(*context);
        GateCallOp::attachInterface<CallModel>(*context);
        CtrlOp::attachInterface<ControlAccessModel, ControlRegionModel>(
            *context);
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

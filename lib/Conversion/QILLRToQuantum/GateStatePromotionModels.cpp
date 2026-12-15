//===- GateStatePromotionModels.cpp - Gate definitions, calls and controls
//-------===//
#include "StatePromotionModels.h"
#include "mlir/IR/DialectRegistry.h"
#include "mlir/Transforms/DialectConversion.h"
#include "quantum-mlir/Conversion/QILLRToQuantum/StatePromotionUtils.h"
#include "quantum-mlir/Dialect/QILLR/IR/QILLROps.h"
#include "quantum-mlir/Dialect/Quantum/IR/QuantumOps.h"

#include "llvm/ADT/STLExtras.h"

namespace mlir::qillr {
namespace {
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

/// Lifts gate calls while preserving source argument positions.
///
/// Quantum references may be interleaved with classical arguments. Successor
/// states follow quantum-formal order, matching the converted gate signature.
struct CallModel : state_promotion::StateAccessOpInterface::
                       ExternalModel<CallModel, GateCallOp> {
    SmallVector<state_promotion::StateAccess>
    getStateAccesses(Operation* op) const
    { return getQuantumStateAccesses(op); }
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

/// Converts a gate definition to borrowed state arguments and state results.
///
/// Source references remain as temporary arguments during body promotion.
/// Finalization returns the latest formal states; cleanup removes the temporary
/// references before the converted gate becomes externally visible.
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

/// Describes the enclosing states consumed by a controlled region.
///
/// The access includes controls and targets; the body receives independent
/// borrowed bindings for its target arguments.
struct ControlAccessModel : state_promotion::StateAccessOpInterface::
                                ExternalModel<ControlAccessModel, CtrlOp> {
    SmallVector<state_promotion::StateAccess>
    getStateAccesses(Operation* op) const
    { return getQuantumStateAccesses(op); }
    StringRef getPromotionUnsupportedReason(Operation* op) const
    { return getScopeUnsupportedReason(op); }
};

/// Converts a controlled body with independent borrowed target bindings.
///
/// The body yields updated targets while Quantum control semantics forward the
/// controls. The enclosing access receives successors for every supplied state.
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

} // namespace

void registerGateStatePromotionModels(DialectRegistry &registry)
{
    registry.addExtension(+[](MLIRContext* context, QILLRDialect*) {
        GateOp::attachInterface<GateRegionModel>(*context);
        GateCallOp::attachInterface<CallModel>(*context);
        CtrlOp::attachInterface<ControlAccessModel, ControlRegionModel>(
            *context);
    });
}
} // namespace mlir::qillr

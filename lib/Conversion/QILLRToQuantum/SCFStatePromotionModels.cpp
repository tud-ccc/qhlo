//===- SCFStatePromotionModels.cpp - Structured state promotion -----------===//
#include "StatePromotionModels.h"
#include "mlir/Dialect/SCF/IR/SCF.h"
#include "mlir/IR/DialectRegistry.h"
#include "mlir/Transforms/DialectConversion.h"
#include "quantum-mlir/Conversion/QILLRToQuantum/StatePromotionUtils.h"
#include "quantum-mlir/Dialect/QILLR/IR/QILLRAccess.h"
#include "quantum-mlir/Dialect/QILLR/IR/QILLROps.h"

#include "llvm/ADT/STLExtras.h"
#include "llvm/ADT/SetVector.h"

namespace mlir::qillr {
namespace {
/// Whole-root groups have stable extents across structured boundaries. Discover
/// captures in source access order, including logical multi-root selections.
static SmallVector<state_promotion::StateRoot> getCapturedRoots(Operation* op)
{
    llvm::SetVector<Value> captured;
    for (Region &region : op->getRegions()) {
        region.walk<WalkOrder::PreOrder>([&](Operation* nested) -> WalkResult {
            auto access =
                dyn_cast<state_promotion::StateAccessOpInterface>(nested);
            if (!access) return WalkResult::advance();
            for (auto description : access.getStateAccesses()) {
                auto reference =
                    resolveRegisterReference(description.reference);
                if (failed(reference)) continue;
                for (auto segment : reference->segments) {
                    Operation* owner =
                        segment.reg.getParentBlock()->getParentOp();
                    if (!op->isAncestor(owner)) captured.insert(segment.reg);
                }
            }
            // Region accesses summarize their borrowed roots. Their descendants
            // use independent bindings and must not be counted again here.
            return isa<state_promotion::StateRegionOpInterface>(nested)
                       ? WalkResult::skip()
                       : WalkResult::advance();
        });
    }
    SmallVector<state_promotion::StateRoot> roots;
    for (Value root : captured)
        roots.push_back({root, cast<QRegType>(root.getType()).getSize()});
    return roots;
}

static StringRef getSCFUnsupportedReason(Operation* op)
{
    if (llvm::any_of(
            op->getOperandTypes(),
            [](Type type) { return isa<QRegType>(type); })
        || llvm::any_of(op->getResultTypes(), [](Type type) {
               return isa<QRegType>(type);
           }))
        return "requires captured quantum references and ordinary SCF "
               "operands/results";
    for (Region &region : op->getRegions()) {
        if (region.empty() && isa<scf::IfOp>(op)) continue;
        if (!region.hasOneBlock()) return "requires single-block SCF regions";
        if (llvm::any_of(region.front().getArgumentTypes(), [](Type type) {
                return isa<QRegType>(type);
            }))
            return "requires ordinary source SCF block arguments";
    }
    return {};
}

/// Summarizes an SCF operation's captured roots as whole-root transitions.
///
/// Capture order determines the state order used by all entries and exits.
/// Nested region accesses supply their own summaries of enclosing state.
template<typename Op>
struct StructuredAccessModel
        : state_promotion::StateAccessOpInterface::
              ExternalModel<StructuredAccessModel<Op>, Op> {
    SmallVector<state_promotion::StateAccess>
    getStateAccesses(Operation* op) const
    {
        SmallVector<state_promotion::StateAccess> accesses;
        for (auto root : getCapturedRoots(op))
            accesses.push_back(
                {root.reference, state_promotion::StateAccessKind::Transition});
        return accesses;
    }
    StringRef getPromotionUnsupportedReason(Operation* op) const
    { return getSCFUnsupportedReason(op); }
};

/// Extend a loop's existing classical signature with unmapped incoming states.
/// Source references are captures and do not become historical state operands.
static SmallVector<state_promotion::StateBinding> bindCapturedRoots(
    Region &region,
    ArrayRef<state_promotion::StateRoot> roots,
    ValueRange incoming,
    bool loop,
    ConversionPatternRewriter &rewriter)
{
    Block* body = &region.front();
    SmallVector<Value> states(incoming);
    if (loop && !incoming.empty()) {
        unsigned originalCount = body->getNumArguments();
        TypeConverter::SignatureConversion signature(originalCount);
        for (BlockArgument argument : body->getArguments())
            signature.addInputs(
                argument.getArgNumber(),
                ArrayRef<Type>{argument.getType()});
        auto types = llvm::to_vector(incoming.getTypes());
        signature.addInputs(types);
        body = rewriter.applySignatureConversion(body, signature);
        states.assign(body->args_begin() + originalCount, body->args_end());
    }
    SmallVector<state_promotion::StateBinding> bindings;
    for (auto [root, state] : llvm::zip_equal(roots, states))
        bindings.push_back({root, state});
    return bindings;
}

/// Threads borrowed whole-root states through supported SCF regions.
///
/// Branches capture incoming states, while loops append state operands and
/// block arguments. Each region is promoted independently, and finalization
/// appends its latest states to the original terminator operands. Unchanged
/// paths forward their incoming state, including loop exits that skip the after
/// region.
///
/// The original classical signature is preserved. Region-local allocations must
/// be released within the same region execution; captured roots remain
/// borrowed.
template<typename Op>
struct StructuredRegionModel
        : state_promotion::StateRegionOpInterface::
              ExternalModel<StructuredRegionModel<Op>, Op> {
    SmallVector<state_promotion::StateRoot>
    getEntryStateRoots(Operation* op, Region &) const
    { return getCapturedRoots(op); }
    bool requiresBalancedLocalLifetimes(Operation*) const { return true; }
    StringRef getPromotionUnsupportedReason(Operation* op) const
    { return getSCFUnsupportedReason(op); }

    state_promotion::StateRegionSetup setupStateRegion(
        Operation* source,
        ValueRange states,
        ValueRange remappedOperands,
        ConversionPatternRewriter &rewriter) const
    {
        auto roots = getCapturedRoots(source);
        bool loop = isa<scf::ForOp, scf::WhileOp>(source);
        // Construct the same SCF operation with its original attributes and
        // ordinary results. Loop operands additionally carry whole-root states.
        OperationState state(source->getLoc(), source->getName());
        state.addOperands(remappedOperands);
        if (loop) state.addOperands(states);
        state.addTypes(source->getResultTypes());
        state.addTypes(states.getTypes());
        state.addAttributes(source->getAttrs());
        for (unsigned i = 0; i < source->getNumRegions(); ++i)
            state.addRegion();
        Operation* converted = rewriter.create(state);
        state_promotion::StateRegionSetup setup{converted, {}};
        for (auto [oldRegion, region] :
             llvm::zip_equal(source->getRegions(), converted->getRegions())) {
            rewriter.inlineRegionBefore(oldRegion, region, region.end());
            if (region.empty()) {
                if (states.empty()) continue;
                // An if without an else still forwards incoming quantum state.
                rewriter.createBlock(&region);
                scf::YieldOp::create(rewriter, source->getLoc());
            }
            auto bindings =
                bindCapturedRoots(region, roots, states, loop, rewriter);
            setup.regions.push_back({&region, std::move(bindings)});
        }
        return setup;
    }

    state_promotion::StateAccessRewrite finalizeStateRegion(
        Operation* source,
        Operation* converted,
        ArrayRef<state_promotion::StateRegionExit> exits,
        ConversionPatternRewriter &rewriter) const
    {
        for (const auto &exit : exits) {
            Operation* terminator = exit.region->front().getTerminator();
            rewriter.setInsertionPoint(terminator);
            if (auto condition = dyn_cast<scf::ConditionOp>(terminator)) {
                SmallVector<Value> arguments(condition.getArgs());
                llvm::append_range(arguments, exit.states);
                scf::ConditionOp::create(
                    rewriter,
                    terminator->getLoc(),
                    condition.getCondition(),
                    arguments);
            } else {
                SmallVector<Value> arguments(terminator->getOperands());
                llvm::append_range(arguments, exit.states);
                scf::YieldOp::create(rewriter, terminator->getLoc(), arguments);
            }
            rewriter.eraseOp(terminator);
        }
        auto results = converted->getResults();
        unsigned ordinaryCount = source->getNumResults();
        return {
            SmallVector<Value>(results.drop_front(ordinaryCount)),
            SmallVector<Value>(results.take_front(ordinaryCount))};
    }

    void cleanupStateRegion(
        Operation*,
        Operation* converted,
        ConversionPatternRewriter &rewriter) const
    { cleanupQuantumStateRegions(converted, rewriter); }
};
} // namespace

void registerSCFStatePromotionModels(DialectRegistry &registry)
{
    registry.addExtension(+[](MLIRContext* context, scf::SCFDialect*) {
        scf::IfOp::attachInterface<
            StructuredAccessModel<scf::IfOp>,
            StructuredRegionModel<scf::IfOp>>(*context);
        scf::ForOp::attachInterface<
            StructuredAccessModel<scf::ForOp>,
            StructuredRegionModel<scf::ForOp>>(*context);
        scf::WhileOp::attachInterface<
            StructuredAccessModel<scf::WhileOp>,
            StructuredRegionModel<scf::WhileOp>>(*context);
        scf::IndexSwitchOp::attachInterface<
            StructuredAccessModel<scf::IndexSwitchOp>,
            StructuredRegionModel<scf::IndexSwitchOp>>(*context);
    });
}
} // namespace mlir::qillr

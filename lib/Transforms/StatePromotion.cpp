//===- StatePromotion.cpp - Ordered state promotion driver ---------------===//
#include "quantum-mlir/Transforms/StatePromotion.h"

#include "mlir/IR/Diagnostics.h"
#include "quantum-mlir/Transforms/StatePartitioning.h"

#include "llvm/ADT/DenseSet.h"
#include "llvm/ADT/STLExtras.h"

#include <string>

namespace mlir {
namespace state_promotion {
namespace {
using StateEnvironment = llvm::DenseMap<Value, RootState>;

static FailureOr<StateReference>
resolveReference(Value reference, const StateEnvironment &roots)
{
    if (auto binding = roots.find(reference); binding != roots.end())
        return StateReference{
            {{reference, 0, 1, uint64_t(binding->second.extent)}},
            uint64_t(binding->second.extent),
            false,
            true};
    Operation* producer = reference.getDefiningOp();
    if (!producer) return failure();
    if (auto model = dyn_cast<StateReferenceOpInterface>(producer))
        return model.resolveStateReference(reference);
    if (auto model = dyn_cast<StateRootOpInterface>(producer)) {
        StateRoot root = model.getStateRoot();
        if (root.reference == reference)
            return StateReference{
                {{reference, 0, 1, uint64_t(root.extent)}},
                uint64_t(root.extent),
                false,
                true};
    }
    return failure();
}

/// Materializes the gather and scatter wiring of one checked state access.
///
/// Gathering retains unselected pieces while assembling logical operands.
/// Scattering replaces the selected pieces and reconstructs the complete roots.
/// Current-state lookup and environment updates remain with the driver.
///
/// @pre    The partitioning and policy outlive this materializer.
/// @pre    gather() is called once, followed by scatter() once.
class StatePartitionMaterializer {
public:
    StatePartitionMaterializer(
        const StatePartitioning &partitioning,
        const StatePromotionPolicy &policy)
            : partitioning(partitioning),
              policy(policy)
    {}

    /// Assembles logical operands from @p incoming states in root order.
    ///
    /// @pre    There is one incoming state per partitioned root.
    SmallVector<Value> gather(
        ConversionPatternRewriter &rewriter,
        Location loc,
        ValueRange incoming,
        TypeRange referenceTypes)
    {
        assert(incoming.size() == partitioning.roots.size());
        for (auto [index, input] : llvm::enumerate(incoming)) {
            rootTypes.push_back(input.getType());
            pieces.push_back(policy.split(
                loc,
                input,
                partitioning.getRootPieceExtents(index),
                rewriter));
        }
        SmallVector<Value> arguments;
        for (const auto &argument : partitioning.arguments) {
            SmallVector<Value> selected;
            for (auto piece : argument.pieces)
                selected.push_back(pieces[piece.root][piece.piece]);
            auto type = policy.getStateType(
                referenceTypes[argument.reference],
                argument.extent);
            arguments.push_back(policy.merge(loc, type, selected, rewriter));
        }
        return arguments;
    }

    /// Reconstructs root states from @p results and the retained remainder.
    ///
    /// @pre    Results correspond to the operands returned by gather().
    SmallVector<Value> scatter(
        ConversionPatternRewriter &rewriter,
        Location loc,
        ValueRange results)
    {
        for (auto [index, result] : llvm::enumerate(results)) {
            auto outputs = policy.split(
                loc,
                result,
                partitioning.getArgumentPieceExtents(index),
                rewriter);
            for (auto [piece, output] :
                 llvm::zip_equal(partitioning.arguments[index].pieces, outputs))
                pieces[piece.root][piece.piece] = output;
        }
        SmallVector<Value> successors;
        for (auto [type, partitionPieces] : llvm::zip_equal(rootTypes, pieces))
            successors.push_back(
                policy.merge(loc, type, partitionPieces, rewriter));
        return successors;
    }

private:
    const StatePartitioning &partitioning;
    const StatePromotionPolicy &policy;
    SmallVector<Type> rootTypes;
    SmallVector<SmallVector<Value>> pieces;
};

struct RootPromotion : OpInterfaceConversionPattern<StateRootOpInterface> {
    RootPromotion(MLIRContext* context, StatePromotionDriver &driver)
            : OpInterfaceConversionPattern(context),
              driver(driver)
    {}
    LogicalResult matchAndRewrite(
        StateRootOpInterface model,
        ArrayRef<Value>,
        ConversionPatternRewriter &rewriter) const override
    { return driver.promoteRoot(model, rewriter); }
    StatePromotionDriver &driver;
};

struct StateRegionPromotion
        : OpInterfaceConversionPattern<StateRegionOpInterface> {
    StateRegionPromotion(MLIRContext* context, StatePromotionDriver &driver)
            : OpInterfaceConversionPattern(context),
              driver(driver)
    {}
    LogicalResult matchAndRewrite(
        StateRegionOpInterface region,
        ArrayRef<Value>,
        ConversionPatternRewriter &rewriter) const override
    {
        if (isa<StateAccessOpInterface>(region.getOperation()))
            return failure();
        return driver.promoteRegion(region, rewriter);
    }
    StatePromotionDriver &driver;
};

struct StateAccessPromotion
        : OpInterfaceConversionPattern<StateAccessOpInterface> {
    StateAccessPromotion(MLIRContext* context, StatePromotionDriver &driver)
            : OpInterfaceConversionPattern(context),
              driver(driver)
    { setHasBoundedRewriteRecursion(); }
    LogicalResult matchAndRewrite(
        StateAccessOpInterface model,
        ArrayRef<Value> operands,
        ConversionPatternRewriter &rewriter) const override
    { return driver.promoteStateAccess(model, operands, rewriter); }
    StatePromotionDriver &driver;
};

static FailureOr<StatePartitioning> checkStateAccess(
    ArrayRef<StateAccess> accesses,
    StateOverlapPolicy overlapPolicy,
    const StateEnvironment &roots,
    std::string &reason)
{
    auto reject = [&](StringRef message) -> FailureOr<StatePartitioning> {
        reason = message.str();
        return failure();
    };
    if (accesses.empty()) return StatePartitioning{};
    if (llvm::any_of(accesses, [](StateAccess access) {
            return access.kind == StateAccessKind::LifetimeEnd;
        })) {
        if (accesses.size() != 1)
            return reject("requires a single whole-root lifetime end");
        auto root = roots.find(accesses.front().reference);
        if (root == roots.end() || !root->second.current)
            return reject("requires a live whole owned allocation");
        if (!root->second.owned)
            return reject("cannot deallocate borrowed state");
        return StatePartitioning{};
    }
    SmallVector<StateReference> references;
    SmallVector<StateRoot> rootExtents;
    llvm::SmallDenseSet<Value, 8> seen;
    for (auto access : accesses) {
        auto reference = resolveReference(access.reference, roots);
        if (failed(reference) || reference->hasUnknownProvenance)
            return reject("requires known reference provenance");
        for (auto segment : reference->segments) {
            auto root = roots.find(segment.root);
            if (root == roots.end() || !root->second.current)
                return reject("requires a live local allocation");
            if (seen.insert(segment.root).second)
                rootExtents.push_back({segment.root, root->second.extent});
        }
        // Entry contracts establish disjoint roots in this environment. The
        // partitioner checks actual duplicate positions, including within a
        // reference spanning several borrowed roots.
        reference->hasDistinctLocations = true;
        references.push_back(std::move(*reference));
    }
    return computeStatePartitioning(
        rootExtents,
        references,
        overlapPolicy,
        reason);
}

/// Follow only modeled aliases. A source reference in a terminator or an
/// explicit structured loop binding transfers storage across a region boundary.
static bool escapesLocalRegion(Value reference)
{
    SmallVector<Value> pending{reference};
    llvm::SmallDenseSet<Value, 8> visited;
    while (!pending.empty()) {
        Value value = pending.pop_back_val();
        if (!visited.insert(value).second) continue;
        for (Operation* user : value.getUsers()) {
            if (user->hasTrait<OpTrait::IsTerminator>()) return true;
            if (auto region = dyn_cast<StateRegionOpInterface>(user))
                if (region.requiresBalancedLocalLifetimes()) return true;
            if (isa<StateReferenceOpInterface>(user))
                llvm::append_range(pending, user->getResults());
        }
    }
    return false;
}

static LogicalResult analyzeStateBlock(
    Block &block,
    StateEnvironment environment,
    bool balancedLifetimes);

static LogicalResult
analyzeStateOperation(Operation* op, StateEnvironment &environment)
{
    StringRef unsupported;
    if (auto root = dyn_cast<StateRootOpInterface>(op)) {
        unsupported = root.getPromotionUnsupportedReason();
        if (unsupported.empty()) {
            auto description = root.getStateRoot();
            environment.try_emplace(
                description.reference,
                RootState{description.reference, description.extent});
        }
    } else if (auto reference = dyn_cast<StateReferenceOpInterface>(op)) {
        unsupported = reference.getPromotionUnsupportedReason();
    } else if (auto access = dyn_cast<StateAccessOpInterface>(op)) {
        unsupported = access.getPromotionUnsupportedReason();
        if (unsupported.empty()) {
            auto accesses = access.getStateAccesses();
            std::string reason;
            if (failed(checkStateAccess(
                    accesses,
                    access.getStateOverlapPolicy(),
                    environment,
                    reason)))
                return op->emitError(reason);
            if (!accesses.empty()
                && accesses.front().kind == StateAccessKind::LifetimeEnd)
                environment.at(accesses.front().reference).current = {};
        }
    }
    auto regionModel = dyn_cast<StateRegionOpInterface>(op);
    if (unsupported.empty() && regionModel)
        unsupported = regionModel.getPromotionUnsupportedReason();
    if (!unsupported.empty()) return op->emitError(unsupported);

    for (Region &region : op->getRegions()) {
        StateEnvironment entry;
        if (regionModel && !region.empty())
            for (auto root : regionModel.getEntryStateRoots(region))
                entry.try_emplace(
                    root.reference,
                    RootState{root.reference, root.extent, false});
        for (Block &block : region)
            if (failed(analyzeStateBlock(
                    block,
                    entry,
                    regionModel
                        && regionModel.requiresBalancedLocalLifetimes())))
                return failure();
    }
    return success();
}

static LogicalResult analyzeStateBlock(
    Block &block,
    StateEnvironment environment,
    bool balancedLifetimes)
{
    for (Operation &op : block)
        if (failed(analyzeStateOperation(&op, environment))) return failure();
    if (balancedLifetimes) {
        // Diagnose in source order, independently of DenseMap iteration order.
        for (Operation &op : block) {
            auto root = dyn_cast<StateRootOpInterface>(op);
            if (root && environment.at(root.getStateRoot().reference).current)
                return op.emitError(
                    "requires a balanced region-local allocation lifetime");
        }
    }
    return success();
}
} // namespace

LogicalResult StatePromotionDriver::analyze(Operation* scope) const
{
    // Check escapes before signatures so the diagnostic identifies the owned
    // allocation, even when its escape makes an enclosing signature
    // unsupported.
    auto escapes = scope->walk([&](StateRootOpInterface root) -> WalkResult {
        auto region =
            dyn_cast_or_null<StateRegionOpInterface>(root->getParentOp());
        if (!region || !region.requiresBalancedLocalLifetimes())
            return WalkResult::advance();
        if (!escapesLocalRegion(root.getStateRoot().reference))
            return WalkResult::advance();
        root->emitError("cannot let a region-local allocation escape");
        return WalkResult::interrupt();
    });
    if (escapes.wasInterrupted()) return failure();
    StateEnvironment environment;
    return analyzeStateOperation(scope, environment);
}

LogicalResult StatePromotionDriver::checkOrder(
    Operation* op,
    ConversionPatternRewriter &rewriter)
{
    // Track a cursor per block. Scanning disjoint intervals avoids quadratic
    // rescans as target operations accumulate before source state-access
    // operations.
    auto [entry, inserted] =
        nextOperations.try_emplace(op->getBlock(), nullptr);
    if (inserted) {
        for (Operation &candidate : *op->getBlock()) {
            if (isa<StateRootOpInterface, StateAccessOpInterface>(candidate)) {
                entry->second = &candidate;
                break;
            }
        }
    }
    if (entry->second != op)
        return rewriter.notifyMatchFailure(
            op,
            "requires source-order state promotion");
    return success();
}

void StatePromotionDriver::finishOperation(Operation* op)
{
    Operation* next = op->getNextNode();
    while (next && !isa<StateRootOpInterface, StateAccessOpInterface>(next))
        next = next->getNextNode();
    nextOperations[op->getBlock()] = next;
}

LogicalResult StatePromotionDriver::promoteRoot(
    StateRootOpInterface op,
    ConversionPatternRewriter &rewriter)
{
    if (auto reason = op.getPromotionUnsupportedReason(); !reason.empty())
        return rewriter.notifyMatchFailure(op, reason);
    if (failed(checkOrder(op, rewriter))) return failure();
    auto root = op.getStateRoot();
    if (isPromoted(root.reference))
        return rewriter.notifyMatchFailure(
            op,
            "root has already been promoted");
    Value initial = policy.createInitialState(root, rewriter);
    // Keep storage identity stable until strict reference cleanup.
    rewriter.modifyOpInPlace(op, [&] {
        roots.try_emplace(root.reference, RootState{initial, root.extent});
    });
    finishOperation(op);
    return success();
}

FailureOr<StateAccessRewrite> StatePromotionDriver::convertRegion(
    StateRegionOpInterface op,
    ValueRange states,
    ValueRange remappedOperands,
    ConversionPatternRewriter &rewriter)
{
    OpBuilder::InsertionGuard insertion(rewriter);
    auto setup = op.setupStateRegion(states, remappedOperands, rewriter);
    // Nested legalization may inspect the enclosing target while it is under
    // construction. Source and target SCF operations share their operation
    // name.
    promotedRegions.insert(setup.converted);
    StateEnvironment outer = std::move(roots);
    SmallVector<StateRegionExit> exits;
    for (auto &entry : setup.regions) {
        roots.clear();
        for (auto binding : entry.bindings)
            roots.try_emplace(
                binding.root.reference,
                RootState{binding.incoming, binding.root.extent, false});
        Block &body = entry.region->front();
        // Finalization owns terminators, including scf.condition and scf.yield.
        for (Operation &nested :
             llvm::make_early_inc_range(body.without_terminator())) {
            if (failed(rewriter.legalize(&nested))) {
                roots = std::move(outer);
                return failure();
            }
        }
        StateRegionExit exit{entry.region, {}};
        for (auto binding : entry.bindings)
            exit.states.push_back(roots.at(binding.root.reference).current);
        exits.push_back(std::move(exit));
        roots.clear();
        nextOperations.erase(&body);
    }
    roots = std::move(outer);
    auto results = op.finalizeStateRegion(setup.converted, exits, rewriter);
    op.cleanupStateRegion(setup.converted, rewriter);
    return results;
}

LogicalResult StatePromotionDriver::promoteRegion(
    StateRegionOpInterface op,
    ConversionPatternRewriter &rewriter)
{
    if (auto reason = op.getPromotionUnsupportedReason(); !reason.empty())
        return rewriter.notifyMatchFailure(op, reason);
    if (failed(convertRegion(op, {}, {}, rewriter))) return failure();
    rewriter.eraseOp(op);
    return success();
}

LogicalResult StatePromotionDriver::promoteStateAccess(
    StateAccessOpInterface op,
    ValueRange remappedOperands,
    ConversionPatternRewriter &rewriter)
{
    if (auto reason = op.getPromotionUnsupportedReason(); !reason.empty())
        return rewriter.notifyMatchFailure(op, reason);
    if (failed(checkOrder(op, rewriter))) return failure();
    auto accesses = op.getStateAccesses();
    std::string reason;
    auto partitioning =
        checkStateAccess(accesses, op.getStateOverlapPolicy(), roots, reason);
    if (failed(partitioning)) return rewriter.notifyMatchFailure(op, reason);
    SmallVector<Value> replacements;
    if (!accesses.empty()
        && accesses.front().kind == StateAccessKind::LifetimeEnd) {
        auto &root = roots.at(accesses.front().reference);
        auto results = op.rewriteWithStates(
            ValueRange{root.current},
            remappedOperands,
            rewriter);
        assert(results.states.empty() && "lifetime end must not return state");
        replacements = std::move(results.replacements);
        root.current = {};
    } else {
        SmallVector<Value> incoming;
        for (const auto &partition : partitioning->roots)
            incoming.push_back(roots.at(partition.root).current);
        auto referenceTypes = llvm::map_to_vector(
            accesses,
            [](StateAccess access) { return access.reference.getType(); });
        StatePartitionMaterializer materializer(*partitioning, policy);
        auto inputs = materializer.gather(
            rewriter,
            op.getLoc(),
            incoming,
            referenceTypes);
        SmallVector<Value> results;
        if (auto region = dyn_cast<StateRegionOpInterface>(op.getOperation())) {
            auto converted =
                convertRegion(region, inputs, remappedOperands, rewriter);
            if (failed(converted)) return failure();
            results = std::move(converted->states);
            replacements = std::move(converted->replacements);
        } else {
            auto rewritten =
                op.rewriteWithStates(inputs, remappedOperands, rewriter);
            results = std::move(rewritten.states);
            replacements = std::move(rewritten.replacements);
        }
        assert(
            results.size() == inputs.size()
            && "transition must return one successor per supplied state");
        auto successors = materializer.scatter(rewriter, op.getLoc(), results);
        for (auto [partition, successor] :
             llvm::zip_equal(partitioning->roots, successors))
            roots.at(partition.root).current = successor;
    }
    assert(
        replacements.size() == op->getNumResults()
        && "rewrite must replace all ordinary source results");
    finishOperation(op);
    rewriter.replaceOp(op, replacements);
    return success();
}

void StatePromotionDriver::populatePatterns(RewritePatternSet &patterns)
{
    patterns.add<RootPromotion, StateAccessPromotion, StateRegionPromotion>(
        patterns.getContext(),
        *this);
}
} // namespace state_promotion
} // namespace mlir

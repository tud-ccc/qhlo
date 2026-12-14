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

static FailureOr<StateReference>
resolveReference(Value reference, const llvm::DenseMap<Value, RootState> &roots)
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

/// Materialize a checked partitioning. State lookup and environment updates
/// belong to the driver; the materializer retains only emission-local values.
class StatePartitionMaterializer {
public:
    StatePartitionMaterializer(
        const StatePartitioning &partitioning,
        const StatePromotionPolicy &policy)
            : partitioning(partitioning),
              policy(policy)
    {}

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

struct RootPromotion : ConversionPattern {
    RootPromotion(MLIRContext* context, StatePromotionDriver &driver)
            : ConversionPattern(MatchAnyOpTypeTag(), 1, context),
              driver(driver)
    {}
    LogicalResult matchAndRewrite(
        Operation* op,
        ArrayRef<Value>,
        ConversionPatternRewriter &rewriter) const override
    {
        auto model = dyn_cast<StateRootOpInterface>(op);
        if (!model) return failure();
        return driver.promoteRoot(model, rewriter);
    }
    StatePromotionDriver &driver;
};

struct StateRegionPromotion : ConversionPattern {
    StateRegionPromotion(MLIRContext* context, StatePromotionDriver &driver)
            : ConversionPattern(MatchAnyOpTypeTag(), 1, context),
              driver(driver)
    {}
    LogicalResult matchAndRewrite(
        Operation* op,
        ArrayRef<Value>,
        ConversionPatternRewriter &rewriter) const override
    {
        auto region = dyn_cast<StateRegionOpInterface>(op);
        if (!region || isa<StateAccessOpInterface>(op)) return failure();
        return driver.promoteRegion(region, rewriter);
    }
    StatePromotionDriver &driver;
};

struct StateAccessPromotion : ConversionPattern {
    StateAccessPromotion(MLIRContext* context, StatePromotionDriver &driver)
            : ConversionPattern(MatchAnyOpTypeTag(), 1, context),
              driver(driver)
    { setHasBoundedRewriteRecursion(); }
    LogicalResult matchAndRewrite(
        Operation* op,
        ArrayRef<Value> operands,
        ConversionPatternRewriter &rewriter) const override
    {
        auto model = dyn_cast<StateAccessOpInterface>(op);
        if (!model) return failure();
        return driver.promoteStateAccess(model, operands, rewriter);
    }
    StatePromotionDriver &driver;
};

static FailureOr<StatePartitioning> checkStateAccess(
    StateAccessOpInterface stateOp,
    const llvm::DenseMap<Value, RootState> &roots,
    std::string &reason)
{
    auto reject = [&](StringRef message) -> FailureOr<StatePartitioning> {
        reason = message.str();
        return failure();
    };
    auto accesses = stateOp.getStateAccesses();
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
            if (root == roots.end() || !root->second.current
                || segment.root.getParentBlock() != stateOp->getBlock())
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
        stateOp.getStateOverlapPolicy(),
        reason);
}
} // namespace

LogicalResult StatePromotionDriver::analyze(Operation* scope) const
{
    // Reference values stand in for live contents during this read-only check.
    // They never escape into emitted target IR or the construction environment.
    llvm::DenseMap<Value, RootState> liveRoots;
    auto result = scope->walk<
        WalkOrder::PreOrder>([&](Operation* op) -> WalkResult {
        StringRef unsupported;
        if (auto root = dyn_cast<StateRootOpInterface>(op)) {
            unsupported = root.getPromotionUnsupportedReason();
            if (unsupported.empty()) {
                auto description = root.getStateRoot();
                liveRoots.try_emplace(
                    description.reference,
                    RootState{description.reference, description.extent});
            }
        } else if (auto reference = dyn_cast<StateReferenceOpInterface>(op)) {
            unsupported = reference.getPromotionUnsupportedReason();
        } else if (auto stateOp = dyn_cast<StateAccessOpInterface>(op)) {
            unsupported = stateOp.getPromotionUnsupportedReason();
            if (unsupported.empty()) {
                std::string reason;
                if (failed(checkStateAccess(stateOp, liveRoots, reason))) {
                    op->emitError(reason);
                    return WalkResult::interrupt();
                }
                auto accesses = stateOp.getStateAccesses();
                if (!accesses.empty()
                    && accesses.front().kind == StateAccessKind::LifetimeEnd)
                    liveRoots.at(accesses.front().reference).current = {};
            }
        }
        if (unsupported.empty()) {
            if (auto region = dyn_cast<StateRegionOpInterface>(op)) {
                unsupported = region.getPromotionUnsupportedReason();
                if (unsupported.empty())
                    for (auto entry : region.getEntryStateRoots())
                        liveRoots.try_emplace(
                            entry.reference,
                            RootState{entry.reference, entry.extent, false});
            }
        }
        if (unsupported.empty()) return WalkResult::advance();
        op->emitError(unsupported);
        return WalkResult::interrupt();
    });
    return failure(result.wasInterrupted());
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

FailureOr<SmallVector<Value>> StatePromotionDriver::convertRegion(
    StateRegionOpInterface op,
    ValueRange states,
    ValueRange remappedOperands,
    ConversionPatternRewriter &rewriter)
{
    OpBuilder::InsertionGuard insertion(rewriter);
    auto setup = op.setupStateRegion(states, remappedOperands, rewriter);
    for (auto binding : setup.bindings)
        roots.try_emplace(
            binding.root.reference,
            RootState{binding.incoming, binding.root.extent, false});
    Block &body = setup.converted->getRegion(0).front();
    // The region model replaces the terminator after collecting current states.
    for (Operation &nested :
         llvm::make_early_inc_range(body.without_terminator()))
        if (failed(rewriter.legalize(&nested))) return failure();
    SmallVector<Value> outgoing;
    for (auto binding : setup.bindings)
        outgoing.push_back(roots.at(binding.root.reference).current);
    auto results = op.finalizeStateRegion(setup.converted, outgoing, rewriter);
    // Cleanup can erase identity producers and replace the block. Retire their
    // environment entries before invalidating any stored Values or block keys.
    roots.remove_if(
        [&](auto &entry) { return entry.first.getParentBlock() == &body; });
    nextOperations.erase(&body);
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
    std::string reason;
    auto partitioning = checkStateAccess(op, roots, reason);
    if (failed(partitioning)) return rewriter.notifyMatchFailure(op, reason);
    auto accesses = op.getStateAccesses();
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
            op.getStateAccesses(),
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
            results = std::move(*converted);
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

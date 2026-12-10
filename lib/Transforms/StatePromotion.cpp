//===- StatePromotion.cpp - Ordered state promotion driver ---------------===//
#include "quantum-mlir/Transforms/StatePromotion.h"

#include "mlir/IR/Diagnostics.h"

#include "llvm/ADT/STLExtras.h"
#include "llvm/Support/CheckedArithmetic.h"

#include <string>

namespace mlir {
namespace state_promotion {
namespace {

static FailureOr<StateReference> resolveReference(Value reference)
{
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

struct RootPartition {
    Value root;
    SmallVector<int64_t> cuts;
    SmallVector<int64_t> counts;
    SmallVector<Value> pieces;
};

struct SelectedPiece {
    unsigned root;
    unsigned piece;
};

struct LogicalArgument {
    Type type;
    SmallVector<SelectedPiece> selected;
    SmallVector<int64_t> counts;
};

/// Resolve all selections before partitioning. Every root is split once, and
/// updated and untouched pieces reconstruct the successor roots together.
class ActionWiring {
public:
    ActionWiring(
        llvm::DenseMap<Value, RootState> &roots,
        const StatePromotionPolicy &policy)
            : roots(roots),
              policy(policy)
    {}

    LogicalResult prepare(
        Operation* op,
        ArrayRef<StateAccess> accesses,
        StateOverlapPolicy overlapPolicy,
        std::string &reason);
    SmallVector<Value>
    gather(ConversionPatternRewriter &rewriter, Location loc);
    void scatter(
        ConversionPatternRewriter &rewriter,
        Location loc,
        ValueRange results);

private:
    llvm::DenseMap<Value, RootState> &roots;
    const StatePromotionPolicy &policy;
    SmallVector<RootPartition> partitions;
    SmallVector<LogicalArgument> arguments;
};

LogicalResult ActionWiring::prepare(
    Operation* op,
    ArrayRef<StateAccess> accesses,
    StateOverlapPolicy overlapPolicy,
    std::string &reason)
{
    auto reject = [&](StringRef message) {
        reason = message.str();
        return failure();
    };
    SmallVector<StateReference> references;
    for (auto access : accesses) {
        auto reference = resolveReference(access.reference);
        if (failed(reference) || reference->hasUnknownProvenance)
            return reject("requires known reference provenance");
        if (!reference->hasDistinctLocations
            && overlapPolicy == StateOverlapPolicy::Disjoint)
            return reject("requires distinct selected locations");
        for (auto segment : reference->segments) {
            auto root = roots.find(segment.root);
            if (root == roots.end() || !root->second.current
                || segment.root.getParentBlock() != op->getBlock())
                return reject("requires a live local allocation");
            auto partition =
                llvm::find_if(partitions, [&](const RootPartition &part) {
                    return part.root == segment.root;
                });
            if (partition == partitions.end()) {
                partitions.push_back({
                    segment.root,
                    {0, root->second.extent},
                    {},
                    {}
                });
                partition = std::prev(partitions.end());
            }
            if (segment.stride == 1) {
                auto end =
                    llvm::checkedAdd(segment.start, int64_t(segment.count));
                if (!end) return reject("selection extent overflows");
                partition->cuts.append({segment.start, *end});
            } else {
                // Strided and reversed selections need individually ordered
                // wires.
                for (uint64_t i = 0; i < segment.count; ++i) {
                    auto position = llvm::checkedMulAdd(
                        int64_t(i),
                        segment.stride,
                        segment.start);
                    auto end = position
                                   ? llvm::checkedAdd(*position, int64_t(1))
                                   : std::nullopt;
                    if (!end) return reject("selection index overflows");
                    partition->cuts.append({*position, *end});
                }
            }
        }
        references.push_back(std::move(*reference));
    }
    SmallVector<SmallVector<bool>> selectedPieces;
    for (auto &partition : partitions) {
        llvm::sort(partition.cuts);
        partition.cuts.erase(
            llvm::unique(partition.cuts),
            partition.cuts.end());
        for (auto [start, end] : llvm::zip(
                 llvm::drop_end(partition.cuts),
                 llvm::drop_begin(partition.cuts)))
            partition.counts.push_back(end - start);
        selectedPieces.emplace_back(partition.counts.size(), false);
    }
    for (auto [access, reference] : llvm::zip_equal(accesses, references)) {
        LogicalArgument argument{
            policy.getStateType(access.reference.getType(), reference.count),
            {},
            {}};
        int64_t total = 0;
        for (const auto &segment : reference.segments) {
            unsigned rootIndex = llvm::find_if(
                                     partitions,
                                     [&](const RootPartition &part) {
                                         return part.root == segment.root;
                                     })
                                 - partitions.begin();
            const auto &partition = partitions[rootIndex];
            uint64_t position = 0;
            while (position < segment.count) {
                auto index = llvm::checkedMulAdd(
                    int64_t(position),
                    segment.stride,
                    segment.start);
                if (!index) return reject("selection index overflows");
                auto cut = llvm::lower_bound(partition.cuts, *index);
                assert(cut != partition.cuts.end() && *cut == *index);
                unsigned pieceIndex = cut - partition.cuts.begin();
                int64_t count = partition.counts[pieceIndex];
                auto nextTotal = llvm::checkedAdd(total, count);
                if (!nextTotal) return reject("argument extent overflows");
                total = *nextTotal;
                position += segment.stride == 1 ? count : 1;
                bool &selected = selectedPieces[rootIndex][pieceIndex];
                if (selected) {
                    if (overlapPolicy == StateOverlapPolicy::Disjoint)
                        return reject(
                            "requires disjoint simultaneous state operands");
                    continue;
                }
                selected = true;
                SelectedPiece piece{rootIndex, pieceIndex};
                if (overlapPolicy == StateOverlapPolicy::Union) {
                    arguments.push_back(
                        {policy.getStateType(segment.root.getType(), count),
                         {piece},
                         {count}});
                } else {
                    argument.selected.push_back(piece);
                    argument.counts.push_back(count);
                }
            }
        }
        assert(total == static_cast<int64_t>(reference.count));
        if (overlapPolicy == StateOverlapPolicy::Disjoint)
            arguments.push_back(std::move(argument));
    }
    return success();
}

SmallVector<Value>
ActionWiring::gather(ConversionPatternRewriter &rewriter, Location loc)
{
    for (auto &partition : partitions)
        partition.pieces = policy.split(
            loc,
            roots.at(partition.root).current,
            partition.counts,
            rewriter);
    SmallVector<Value> states;
    for (const auto &argument : arguments) {
        SmallVector<Value> inputs;
        for (auto piece : argument.selected)
            inputs.push_back(partitions[piece.root].pieces[piece.piece]);
        states.push_back(policy.merge(loc, argument.type, inputs, rewriter));
    }
    return states;
}

void ActionWiring::scatter(
    ConversionPatternRewriter &rewriter,
    Location loc,
    ValueRange results)
{
    for (auto [argument, result] : llvm::zip_equal(arguments, results)) {
        auto outputs = policy.split(loc, result, argument.counts, rewriter);
        for (auto [piece, output] : llvm::zip_equal(argument.selected, outputs))
            partitions[piece.root].pieces[piece.piece] = output;
    }
    SmallVector<Value> successors;
    for (const auto &partition : partitions) {
        auto &root = roots.at(partition.root);
        successors.push_back(policy.merge(
            loc,
            policy.getStateType(partition.root.getType(), root.extent),
            partition.pieces,
            rewriter));
    }
    for (auto [partition, successor] : llvm::zip_equal(partitions, successors))
        roots.at(partition.root).current = successor;
}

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

struct ActionPromotion : ConversionPattern {
    ActionPromotion(MLIRContext* context, StatePromotionDriver &driver)
            : ConversionPattern(MatchAnyOpTypeTag(), 1, context),
              driver(driver)
    {}
    LogicalResult matchAndRewrite(
        Operation* op,
        ArrayRef<Value> operands,
        ConversionPatternRewriter &rewriter) const override
    {
        auto model = dyn_cast<StateActionOpInterface>(op);
        if (!model) return failure();
        return driver.promoteAction(model, operands, rewriter);
    }
    StatePromotionDriver &driver;
};

static LogicalResult checkAction(
    StateActionOpInterface action,
    llvm::DenseMap<Value, RootState> &roots,
    ActionWiring &wiring,
    std::string &reason)
{
    auto accesses = action.getStateAccesses();
    if (accesses.empty() || action->getNumResults() != 0) {
        reason = "requires state operands and no ordinary results";
        return failure();
    }
    if (llvm::any_of(accesses, [](StateAccess access) {
            return access.kind == StateAccessKind::LifetimeEnd;
        })) {
        if (accesses.size() != 1) {
            reason = "requires a single whole-root lifetime end";
            return failure();
        }
        auto root = roots.find(accesses.front().reference);
        if (root == roots.end() || !root->second.current) {
            reason = "requires a live whole owned allocation";
            return failure();
        }
        return success();
    }
    return wiring
        .prepare(action, accesses, action.getStateOverlapPolicy(), reason);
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
        } else if (auto action = dyn_cast<StateActionOpInterface>(op)) {
            unsupported = action.getPromotionUnsupportedReason();
            if (unsupported.empty()) {
                ActionWiring wiring(liveRoots, policy);
                std::string reason;
                if (failed(checkAction(action, liveRoots, wiring, reason))) {
                    op->emitError(reason);
                    return WalkResult::interrupt();
                }
                auto access = action.getStateAccesses().front();
                if (access.kind == StateAccessKind::LifetimeEnd)
                    liveRoots.at(access.reference).current = {};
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
    // rescans as target operations accumulate before source actions.
    auto [entry, inserted] =
        nextOperations.try_emplace(op->getBlock(), nullptr);
    if (inserted) {
        for (Operation &candidate : *op->getBlock()) {
            if (isa<StateRootOpInterface, StateActionOpInterface>(candidate)) {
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
    while (next && !isa<StateRootOpInterface, StateActionOpInterface>(next))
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

LogicalResult StatePromotionDriver::promoteAction(
    StateActionOpInterface op,
    ValueRange remappedOperands,
    ConversionPatternRewriter &rewriter)
{
    if (auto reason = op.getPromotionUnsupportedReason(); !reason.empty())
        return rewriter.notifyMatchFailure(op, reason);
    if (failed(checkOrder(op, rewriter))) return failure();
    ActionWiring wiring(roots, policy);
    std::string reason;
    if (failed(checkAction(op, roots, wiring, reason)))
        return rewriter.notifyMatchFailure(op, reason);
    auto access = op.getStateAccesses().front();
    if (access.kind == StateAccessKind::LifetimeEnd) {
        auto &root = roots.at(access.reference);
        auto results = op.rewriteWithStates(
            ValueRange{root.current},
            remappedOperands,
            rewriter);
        assert(results.empty() && "lifetime end must not return state");
        root.current = {};
    } else {
        auto inputs = wiring.gather(rewriter, op.getLoc());
        auto results = op.rewriteWithStates(inputs, remappedOperands, rewriter);
        assert(
            results.size() == inputs.size()
            && "transition must return one successor per supplied state");
        wiring.scatter(rewriter, op.getLoc(), results);
    }
    finishOperation(op);
    rewriter.eraseOp(op);
    return success();
}

void StatePromotionDriver::populatePatterns(RewritePatternSet &patterns)
{ patterns.add<RootPromotion, ActionPromotion>(patterns.getContext(), *this); }
} // namespace state_promotion
} // namespace mlir

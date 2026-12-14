//===- StatePartitioning.cpp - Pure state access partitioning -------------===//
#include "quantum-mlir/Transforms/StatePartitioning.h"

#include "llvm/ADT/DenseMap.h"
#include "llvm/ADT/STLExtras.h"
#include "llvm/Support/CheckedArithmetic.h"

namespace mlir {
namespace state_promotion {

SmallVector<int64_t> StatePartitioning::getRootPieceExtents(unsigned root) const
{
    SmallVector<int64_t> extents;
    const auto &boundaries = roots[root].boundaries;
    for (auto [start, end] :
         llvm::zip(llvm::drop_end(boundaries), llvm::drop_begin(boundaries)))
        extents.push_back(end - start);
    return extents;
}

SmallVector<int64_t>
StatePartitioning::getArgumentPieceExtents(unsigned argument) const
{
    return llvm::map_to_vector(
        arguments[argument].pieces,
        [&](StatePartitionPiece piece) { return getPieceExtent(piece); });
}

FailureOr<StatePartitioning> computeStatePartitioning(
    ArrayRef<StateRoot> roots,
    ArrayRef<StateReference> references,
    StateOverlapPolicy overlapPolicy,
    std::string &reason)
{
    reason.clear();
    auto reject = [&](StringRef message) -> FailureOr<StatePartitioning> {
        reason = message.str();
        return failure();
    };
    StatePartitioning result;
    auto &partitions = result.roots;
    auto &arguments = result.arguments;
    llvm::DenseMap<Value, int64_t> extents;
    for (auto root : roots)
        if (!root.reference || root.extent <= 0
            || !extents.try_emplace(root.reference, root.extent).second)
            return reject("requires unique roots with positive extents");
    if (references.empty()) return reject("requires state references");
    for (const auto &reference : references) {
        if (reference.hasUnknownProvenance)
            return reject("requires known reference provenance");
        if (reference.count == 0 || reference.count > uint64_t(INT64_MAX)
            || reference.segments.empty())
            return reject("requires a positive reference extent fitting int64");
        if (!reference.hasDistinctLocations
            && overlapPolicy == StateOverlapPolicy::Disjoint)
            return reject("requires distinct selected locations");
        for (auto segment : reference.segments) {
            auto root = extents.find(segment.root);
            if (root == extents.end())
                return reject("requires a known root extent");
            if (segment.count == 0 || segment.count > uint64_t(INT64_MAX)
                || segment.stride == 0)
                return reject(
                    "requires nonempty progressions with nonzero stride");
            auto last = llvm::checkedMulAdd(
                int64_t(segment.count - 1),
                segment.stride,
                segment.start);
            if (!last || segment.start < 0 || segment.start >= root->second
                || *last < 0 || *last >= root->second)
                return reject("selection is out of bounds or overflows");
            auto partition =
                llvm::find_if(partitions, [&](const StatePartition &part) {
                    return part.root == segment.root;
                });
            if (partition == partitions.end()) {
                partitions.push_back({
                    segment.root,
                    {0, root->second}
                });
                partition = std::prev(partitions.end());
            }
            if (segment.stride == 1) {
                auto end =
                    llvm::checkedAdd(segment.start, int64_t(segment.count));
                if (!end) return reject("selection extent overflows");
                partition->boundaries.append({segment.start, *end});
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
                    partition->boundaries.append({*position, *end});
                }
            }
        }
    }
    SmallVector<SmallVector<bool>> selectedPieces;
    for (auto &partition : partitions) {
        llvm::sort(partition.boundaries);
        partition.boundaries.erase(
            llvm::unique(partition.boundaries),
            partition.boundaries.end());
        selectedPieces.emplace_back(partition.boundaries.size() - 1, false);
    }
    for (auto [referenceIndex, reference] : llvm::enumerate(references)) {
        StatePartitionArgument argument{
            unsigned(referenceIndex),
            int64_t(reference.count),
            {}};
        int64_t total = 0;
        for (const auto &segment : reference.segments) {
            unsigned rootIndex = llvm::find_if(
                                     partitions,
                                     [&](const StatePartition &part) {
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
                auto cut = llvm::lower_bound(partition.boundaries, *index);
                assert(cut != partition.boundaries.end() && *cut == *index);
                unsigned pieceIndex = cut - partition.boundaries.begin();
                int64_t count = result.getPieceExtent({rootIndex, pieceIndex});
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
                StatePartitionPiece piece{rootIndex, pieceIndex};
                if (overlapPolicy == StateOverlapPolicy::Union) {
                    arguments.push_back(
                        {unsigned(referenceIndex), count, {piece}});
                } else {
                    argument.pieces.push_back(piece);
                }
            }
        }
        if (total != static_cast<int64_t>(reference.count))
            return reject("reference extent does not match its segments");
        if (overlapPolicy == StateOverlapPolicy::Disjoint)
            arguments.push_back(std::move(argument));
    }
    return result;
}

} // namespace state_promotion
} // namespace mlir

//===- StatePartitioning.h - Pure state access partitioning -------*- C++
//-*-===//
#pragma once

#include "quantum-mlir/Transforms/StatePromotionInterfaces.h"

#include "llvm/ADT/ArrayRef.h"

#include <string>

namespace mlir {
namespace state_promotion {

struct StatePartition {
    /// Storage identity only; partition computation never inspects this Value.
    Value root;
    /// Sorted boundaries, including zero and the complete root extent.
    SmallVector<int64_t> boundaries;
};

struct StatePartitionPiece {
    unsigned root;
    unsigned piece;
};

struct StatePartitionArgument {
    /// Index into the input references, supplying the logical register kind.
    unsigned reference;
    int64_t extent;
    SmallVector<StatePartitionPiece> pieces;
};

/// Geometry and ordered correspondence only. No target types, current states,
/// lifetime facts, source operations, or rewriter are retained. Unselected
/// pieces of each root remain available for reconstruction. Union arguments
/// each name one distinct piece, in first-encounter order.
struct StatePartitioning {
    SmallVector<StatePartition> roots;
    SmallVector<StatePartitionArgument> arguments;

    int64_t getPieceExtent(StatePartitionPiece piece) const
    {
        const auto &boundaries = roots[piece.root].boundaries;
        return boundaries[piece.piece + 1] - boundaries[piece.piece];
    }
    SmallVector<int64_t> getRootPieceExtents(unsigned root) const;
    SmallVector<int64_t> getArgumentPieceExtents(unsigned argument) const;
};

/// Compute a partitioning without inspecting or mutating IR. Root identities
/// must be unique and their extents positive; references must describe known,
/// bounded progressions. Only accessed roots appear in encounter order.
/// Failure publishes no partial result and reports a diagnostic-free reason.
FailureOr<StatePartitioning> computeStatePartitioning(
    ArrayRef<StateRoot> roots,
    ArrayRef<StateReference> references,
    StateOverlapPolicy overlapPolicy,
    std::string &reason);

} // namespace state_promotion
} // namespace mlir

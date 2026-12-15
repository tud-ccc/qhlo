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

/// Describes root boundaries and their correspondence to logical operands.
///
/// A partitioning contains access geometry without retaining current states,
/// target types, lifetime facts, or a rewriter. Unselected pieces remain
/// available for reconstructing each root after an access. Under the union
/// policy, each argument names one distinct piece in first-encounter order.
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

/// Computes access boundaries and operand wiring without inspecting IR.
///
/// Checks unique roots with positive extents, known bounded references, and the
/// requested overlap policy. Only accessed roots appear, in encounter order.
///
/// @param[out]         reason  Unsupported-access reason on failure.
///
/// @return A complete partitioning, or failure without emitting diagnostics.
FailureOr<StatePartitioning> computeStatePartitioning(
    ArrayRef<StateRoot> roots,
    ArrayRef<StateReference> references,
    StateOverlapPolicy overlapPolicy,
    std::string &reason);

} // namespace state_promotion
} // namespace mlir

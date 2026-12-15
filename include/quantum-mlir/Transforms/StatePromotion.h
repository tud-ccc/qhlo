//===- StatePromotion.h - Ordered state promotion driver ---------*- C++
//-*-===//
#pragma once

#include "mlir/Transforms/DialectConversion.h"
#include "quantum-mlir/Transforms/StatePromotionInterfaces.h"

#include "llvm/ADT/DenseMap.h"
#include "llvm/ADT/DenseSet.h"

namespace mlir {
namespace state_promotion {

/// Abstract base class for constructing promoted state values.
///
/// The policy supplies target types and operations. StatePartitioning
/// determines the access geometry, while StatePromotionDriver owns the current
/// states. Splitting and merging consuming state must preserve ownership of
/// every piece.
class StatePromotionPolicy {
public:
    virtual ~StatePromotionPolicy() = default;
    /// Gets the target type for @p extent locations of @p referenceType .
    virtual Type getStateType(Type referenceType, int64_t extent) const = 0;
    /// Materializes the initial contents of the owned @p root .
    virtual Value createInitialState(
        StateRoot root,
        ConversionPatternRewriter &rewriter) const = 0;
    /// Splits @p input into pieces in the order specified by @p counts .
    ///
    /// @pre    The positive piece extents cover the complete input state.
    /// @post   Each input location belongs to exactly one returned piece.
    virtual SmallVector<Value> split(
        Location loc,
        Value input,
        ArrayRef<int64_t> counts,
        ConversionPatternRewriter &rewriter) const = 0;
    /// Joins @p inputs in operand order into a state of @p type .
    ///
    /// @pre    The inputs are disjoint and together have the requested extent.
    virtual Value merge(
        Location loc,
        Type type,
        ValueRange inputs,
        ConversionPatternRewriter &rewriter) const = 0;
};

/// Tracks the current contents and lifetime of one storage root.
///
/// A null current value marks an ended lifetime. Borrowed roots may be updated
/// within a region, but only their enclosing owner may end their lifetime.
struct RootState {
    Value current;
    int64_t extent;
    bool owned = true;
};

/// Promotes reference accesses to state SSA values in source order.
///
/// The driver associates storage roots with their latest states, partitions all
/// accesses of an operation together, and records the resulting successor
/// states. Region models establish independent borrowed environments for nested
/// bodies. Source references retain their identity until the conversion removes
/// them.
///
/// The environment is updated alongside IR construction and cannot be rolled
/// back independently. The driver enforces source order within each block.
///
/// @pre    Support and disjointness checks succeed before applying patterns.
/// @pre    Pattern rollback and folding are disabled during conversion.
/// @pre    The driver and its policy outlive every registered pattern.
class StatePromotionDriver {
public:
    explicit StatePromotionDriver(const StatePromotionPolicy &policy)
            : policy(policy)
    {}

    /// Checks modeled operations and source lifetimes within @p scope .
    ///
    /// The caller checks unmodeled operations and proves borrowed-root
    /// disjointness separately. Unsupported models and lifetimes are diagnosed.
    ///
    /// @post   The source IR is unchanged.
    /// @return Success if all modeled operations and lifetimes are supported.
    LogicalResult analyze(Operation* scope) const;
    bool isPromoted(Value root) const { return roots.contains(root); }
    bool isPromotedRegion(Operation* op) const
    { return promotedRegions.contains(op); }
    /// Adds interface conversion patterns that retain a reference to this
    /// driver.
    void populatePatterns(RewritePatternSet &patterns);

    LogicalResult
    promoteRoot(StateRootOpInterface op, ConversionPatternRewriter &rewriter);
    LogicalResult promoteRegion(
        StateRegionOpInterface op,
        ConversionPatternRewriter &rewriter);
    LogicalResult promoteStateAccess(
        StateAccessOpInterface op,
        ValueRange remappedOperands,
        ConversionPatternRewriter &rewriter);

private:
    /// Converts each modeled region in an independent borrowed environment.
    ///
    /// The enclosing environment is restored before finalization and reference
    /// cleanup. Region models own entry bindings and terminator reconstruction.
    FailureOr<StateAccessRewrite> convertRegion(
        StateRegionOpInterface op,
        ValueRange states,
        ValueRange remappedOperands,
        ConversionPatternRewriter &rewriter);
    LogicalResult
    checkOrder(Operation* op, ConversionPatternRewriter &rewriter);
    void finishOperation(Operation* op);
    const StatePromotionPolicy &policy;
    llvm::DenseMap<Value, RootState> roots;
    /// Cursors avoid rescanning already promoted operations in each block.
    llvm::DenseMap<Block*, Operation*> nextOperations;
    /// Target regions may be inspected while nested construction is in
    /// progress.
    llvm::DenseSet<Operation*> promotedRegions;
};
} // namespace state_promotion
} // namespace mlir

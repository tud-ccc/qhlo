//===- StatePromotion.h - Ordered state promotion driver ---------*- C++
//-*-===//
#pragma once

#include "mlir/Transforms/DialectConversion.h"
#include "quantum-mlir/Transforms/StatePromotionInterfaces.h"

#include "llvm/ADT/DenseMap.h"
#include "llvm/ADT/DenseSet.h"

namespace mlir {
namespace state_promotion {

/// Target construction only. StatePartitioning supplies access geometry;
/// the driver and materializer coordinate state lookup and reconstruction. For
/// consuming state, policies must preserve partition ownership without copying
/// root state; classical policies may materialize snapshots.
class StatePromotionPolicy {
public:
    virtual ~StatePromotionPolicy() = default;
    virtual Type getStateType(Type referenceType, int64_t extent) const = 0;
    virtual Value createInitialState(
        StateRoot root,
        ConversionPatternRewriter &rewriter) const = 0;
    virtual SmallVector<Value> split(
        Location loc,
        Value input,
        ArrayRef<int64_t> counts,
        ConversionPatternRewriter &rewriter) const = 0;
    virtual Value merge(
        Location loc,
        Type type,
        ValueRange inputs,
        ConversionPatternRewriter &rewriter) const = 0;
};

struct RootState {
    Value current;
    int64_t extent;
    bool owned = true;
};

/// Owns current states and ordered promotion for one conversion invocation.
/// Access partitioning is pure; materialization returns successor states for
/// this driver to record. The
/// protocol jointly constructs disjoint logical operands or a union of selected
/// pieces, possibly spanning several roots, and handles whole-root lifetime
/// ends. Source references remain alive until strict cleanup.
/// Analyze before construction, disable pattern rollback and folding, and keep
/// the driver and policy alive until conversion completes. Pattern invocations
/// must follow source order; the driver checks this before mutating state.
class StatePromotionDriver {
public:
    explicit StatePromotionDriver(const StatePromotionPolicy &policy)
            : policy(policy)
    {}

    /// Check modeled operations and source lifetimes without mutation. Reports
    /// errors for unsupported models; callers check unmodeled source
    /// operations and prove that distinct borrowed entry roots are disjoint.
    LogicalResult analyze(Operation* scope) const;
    bool isPromoted(Value root) const { return roots.contains(root); }
    bool isPromotedRegion(Operation* op) const
    { return promotedRegions.contains(op); }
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
    llvm::DenseMap<Block*, Operation*> nextOperations;
    llvm::DenseSet<Operation*> promotedRegions;
};
} // namespace state_promotion
} // namespace mlir

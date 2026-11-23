/// Declares joint state and interface contracts for affine-phase analysis.
///
/// @file

#ifndef QUANTUM_MLIR_DIALECT_QUANTUM_ANALYSIS_AFFINEPHASEANALYSISSTATE_H
#define QUANTUM_MLIR_DIALECT_QUANTUM_ANALYSIS_AFFINEPHASEANALYSISSTATE_H

#include "quantum-mlir/Dialect/Quantum/Analysis/AffinePhaseAnalysisStorage.h"
#include "quantum-mlir/Dialect/Quantum/Analysis/affine/GF2AffineRelation.h"

#include <cstddef>
#include <memory>
#include <mlir/IR/TypeRange.h>
#include <mlir/IR/Value.h>
#include <optional>
#include <utility>

namespace mlir::quantum {

/// Affine predicates in quantum-register lane order.
using AffineLaneTuple = llvm::SmallVector<AffineExprRef>;

struct AffineQuantumValueState {
    /// Borrowed quantum SSA value.
    Value value;
    AffineLaneTuple lanes;
};

/// Aligns a complete relation interface by explicit input/output permutations.
///
/// @retval failure Invalid permutation or unequal interface arities.
llvm::FailureOr<gf2::GF2AffineRelation> alignAffinePhaseRelation(
    const gf2::GF2AffineRelation &relation,
    const gf2::RelationSignature &target,
    llvm::ArrayRef<size_t> inputOrder,
    llvm::ArrayRef<size_t> outputOrder);

struct AffinePhaseRelationSnapshot {
    gf2::GF2AffineRelation relation;
    size_t version;
};
using AffinePhaseRelationSnapshotRef =
    std::shared_ptr<const AffinePhaseRelationSnapshot>;

/// Monotone state U < bottom <= R <= top over one fixed signature.
///
/// U is uninitialized. The relation order is set inclusion; join is affine
/// hull. A dimension-n interface has at most n+1 strict growth steps after
/// bottom. Unsupported analysis is reported separately from this domain.
class AffinePhaseRelationState {
public:
    explicit AffinePhaseRelationState(const gf2::RelationSignature &signature)
            : signature(signature)
    {}
    AffinePhaseRelationState(const AffinePhaseRelationState &) = delete;
    AffinePhaseRelationState &
    operator=(const AffinePhaseRelationState &) = delete;

    bool isInitialized() const { return relation.has_value(); }
    /// Borrows the current relation; join may replace it.
    const gf2::GF2AffineRelation* getRelation() const
    { return relation ? &*relation : nullptr; }
    size_t getVersion() const { return version; }

    /// Joins an exactly aligned relation; growth invalidates published facts.
    /// @return Whether the state changed, including initialization to bottom.
    llvm::FailureOr<bool> join(const gf2::GF2AffineRelation &incoming);

    /// Publishes one immutable snapshot per converged version.
    /// @pre The caller established convergence and supported coverage.
    /// @retval failure The state is uninitialized.
    llvm::FailureOr<AffinePhaseRelationSnapshotRef> publish();
    bool isCurrent(const AffinePhaseRelationSnapshotRef &snapshot) const;

private:
    gf2::RelationSignature signature;
    std::optional<gf2::GF2AffineRelation> relation;
    size_t version = 0;
    AffinePhaseRelationSnapshotRef published;
};

/// Complete output tuple under one converged relation version.
///
/// Values remain conditional on the context. Check isCurrent() before reusing
/// a bundle as current facts; retained bundles keep their historical meaning.
class AffinePhaseValueBundle {
public:
    /// Validates and publishes all outputs together.
    /// @pre outputs names the complete producing interface in result order.
    /// values contains its quantum results, omitting classical ports.
    /// @retval failure Incomplete tuple, invalid lanes, or unreachable context.
    static llvm::FailureOr<std::shared_ptr<const AffinePhaseValueBundle>>
    create(
        AffinePhaseRelationSnapshotRef context,
        ValueRange outputs,
        llvm::ArrayRef<AffineQuantumValueState> values);

    const AffinePhaseRelationSnapshotRef &getContext() const { return context; }
    llvm::ArrayRef<AffineQuantumValueState> getValues() const { return values; }
    const AffineQuantumValueState* lookup(Value value) const;

private:
    AffinePhaseValueBundle(
        AffinePhaseRelationSnapshotRef context,
        llvm::ArrayRef<AffineQuantumValueState> values)
            : context(std::move(context)),
              values(values)
    {}

    AffinePhaseRelationSnapshotRef context;
    llvm::SmallVector<AffineQuantumValueState> values;
};

/// Complete typed edge mapping, including classical ports and captures.
class AffinePhaseEdgeMapping {
public:
    /// Binds target port i to source port sourceForTarget[i].
    /// Quantum lane mappings are derived after validating the complete edge.
    static llvm::FailureOr<AffinePhaseEdgeMapping> create(
        TypeRange sourceTypes,
        TypeRange targetTypes,
        llvm::ArrayRef<size_t> sourceForTarget);

    size_t getNumSourceLanes() const { return numSourceLanes; }
    llvm::ArrayRef<size_t> getSourcePorts() const { return sourcePorts; }
    llvm::ArrayRef<size_t> getSourceLanes() const { return sourceLanes; }
    llvm::FailureOr<AffineLaneTuple>
    map(llvm::ArrayRef<AffineExprRef> lanes) const;

private:
    AffinePhaseEdgeMapping(
        size_t count,
        llvm::ArrayRef<size_t> ports,
        llvm::ArrayRef<size_t> lanes)
            : numSourceLanes(count),
              sourcePorts(ports),
              sourceLanes(lanes)
    {}

    size_t numSourceLanes;
    llvm::SmallVector<size_t> sourcePorts;
    llvm::SmallVector<size_t> sourceLanes;
};

} // namespace mlir::quantum

#endif // QUANTUM_MLIR_DIALECT_QUANTUM_ANALYSIS_AFFINEPHASEANALYSISSTATE_H

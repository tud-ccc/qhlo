/// Declares joint state and interface contracts for affine-phase analysis.
///
/// @file

#ifndef QUANTUM_MLIR_DIALECT_QUANTUM_ANALYSIS_AFFINEPHASEANALYSISSTATE_H
#define QUANTUM_MLIR_DIALECT_QUANTUM_ANALYSIS_AFFINEPHASEANALYSISSTATE_H

#include "quantum-mlir/Dialect/Quantum/Analysis/AffinePhaseAnalysisStorage.h"
#include "quantum-mlir/Dialect/Quantum/Analysis/affine/GF2AffineRelation.h"

#include <cstddef>
#include <memory>
#include <mlir/Analysis/DataFlow/DenseAnalysis.h>
#include <mlir/IR/TypeRange.h>
#include <mlir/IR/Value.h>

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

using AffinePhaseRelationRef = std::shared_ptr<const gf2::GF2AffineRelation>;

/// Atomic producer tuple under an immutable joint relation.
class AffinePhaseLattice : public mlir::dataflow::AbstractDenseLattice {
public:
    MLIR_DEFINE_EXPLICIT_INTERNAL_INLINE_TYPE_ID(AffinePhaseLattice)
    using AbstractDenseLattice::AbstractDenseLattice;

    /// Reserved bindings are metadata until the relation is initialized.
    llvm::ArrayRef<AffineQuantumValueState> getBindings() const
    { return values; }
    void prepareBindings(llvm::ArrayRef<AffineQuantumValueState> bindings);
    ChangeResult join(const AbstractDenseLattice &incoming) override;

    bool isInitialized() const { return bool(context); }
    const AffinePhaseRelationRef &getContext() const { return context; }
    const AffineQuantumValueState* lookup(Value value) const;

    /// Validates the complete tuple before updating any facts.
    llvm::FailureOr<ChangeResult> join(
        AffinePhaseRelationRef incoming,
        ValueRange outputs,
        llvm::ArrayRef<AffineQuantumValueState> incomingValues);
    void print(llvm::raw_ostream &stream) const override;

private:
    AffinePhaseRelationRef context;
    llvm::SmallVector<AffineQuantumValueState> values;
};

/// U is null; the first relation fixes the interface.
/// Initialized relations grow by affine hull, including bottom.
class ArmSummaryState : public AnalysisState {
public:
    MLIR_DEFINE_EXPLICIT_INTERNAL_INLINE_TYPE_ID(ArmSummaryState)
    using AnalysisState::AnalysisState;

    const AffinePhaseRelationRef &getRelation() const { return relation; }
    llvm::FailureOr<ChangeResult> join(const gf2::GF2AffineRelation &incoming);
    void print(llvm::raw_ostream &stream) const override;

private:
    AffinePhaseRelationRef relation;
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

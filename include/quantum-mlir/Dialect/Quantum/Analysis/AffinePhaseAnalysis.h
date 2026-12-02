/// Declares circuit affine-phase analysis and observations.
///
/// @file

#ifndef QUANTUM_MLIR_DIALECT_QUANTUM_ANALYSIS_AFFINEPHASEANALYSIS_H
#define QUANTUM_MLIR_DIALECT_QUANTUM_ANALYSIS_AFFINEPHASEANALYSIS_H

#include "quantum-mlir/Dialect/QPU/IR/QPUOps.h"
#include "quantum-mlir/Dialect/Quantum/Analysis/AffinePhaseAnalysisState.h"

#include <llvm/ADT/SmallVector.h>
#include <llvm/Support/raw_ostream.h>
#include <memory>
#include <mlir/Analysis/DataFlowFramework.h>
#include <optional>
#include <string>

namespace mlir::quantum {

struct AffinePhaseFailure {
    /// Borrowed offending operation; null for a missing root.
    Operation* operation;
    std::string reason;
};

/// Temporary normalized facts; the site and context borrow the fixed analysis.
struct AffinePhaseCandidate {
    Operation* operation;
    AffineLaneTuple predicates;
    const gf2::GF2AffineRelation* context;
};

/// Tests whole-tuple equality under a shared context and optional restriction.
/// @retval failure Invalid predicates, widths, or incompatible contexts.
llvm::FailureOr<gf2::PredicateProof> provePhasePredicatesEqual(
    const AffinePhaseCandidate &left,
    const AffinePhaseCandidate &right,
    const gf2::GF2AffineRelation* restriction = nullptr);
/// Tests whether every predicate is zero under the restricted context.
llvm::FailureOr<gf2::PredicateProof> provePhasePredicatesZero(
    const AffinePhaseCandidate &candidate,
    const gf2::GF2AffineRelation* restriction = nullptr);

class AffinePhaseDataFlow;

/// Read-only affine support analysis for one circuit.
///
/// @pre Single-threaded access; verified, fixed IR outliving this analysis.
/// Fresh symbols are stable per entry, alloc, or H result.
/// Expression handles may outlive the analysis.
/// Failures retain the first offending operation and reason for getFailure().
class AffinePhaseAnalysis {
public:
    explicit AffinePhaseAnalysis(qpu::CircuitOp circuit);
    ~AffinePhaseAnalysis();

    /// Collects borrowed phase sites from IR after successful convergence.
    /// Collection does not change facts.
    llvm::FailureOr<llvm::SmallVector<AffinePhaseCandidate>>
    collectPhaseCandidates();

    /// Solves once for fixed IR; unsupported structure or transfers fail.
    LogicalResult analyze();
    /// Gets the retained circuit execution failure without emitting
    /// diagnostics.
    const std::optional<AffinePhaseFailure> &getFailure() const
    { return circuitFailure; }
    /// Read-only framework access; null until analysis succeeds.
    const DataFlowSolver* getSolver() const
    { return completed && !circuitFailure ? solver.get() : nullptr; }
    /// Borrowed framework states; null before success or outside this circuit.
    /// The IR must remain fixed for the lifetime of the analysis.
    const AffinePhaseLattice* getStateAfter(Operation* operation) const;
    const AffinePhaseLattice* getEntryState(Block* block) const;
    /// Resolves a value in the use's lexical scope, including formal captures.
    const AffineQuantumValueState* lookup(Value value, Block &scope) const;

    /// Prints analysis using IR-order value and symbol names.
    void print(llvm::raw_ostream &stream, size_t circuitIndex = 0);

private:
    friend class AffinePhaseDataFlow;
    LogicalResult fail(Operation* operation, std::string reason);
    LogicalResult checkOperation(Operation* operation);
    llvm::FailureOr<llvm::SmallVector<AffineQuantumValueState>>
    inferPrimitiveSupport(
        Operation* operation,
        const gf2::SymbolEnvironment &scope,
        llvm::ArrayRef<AffineLaneTuple> operands);

    LogicalResult prepareBlock(
        Block &block,
        ValueRange inputs,
        gf2::SymbolEnvironment &scope);
    AffineLaneTuple freshLanes(
        const AffinePhaseLattice &state,
        gf2::SymbolEnvironment &scope,
        Value value);
    AffineLaneTuple getPreparedLanes(Value value);

    qpu::CircuitOp circuit;
    AffinePhaseAnalysisStorage storage;
    std::unique_ptr<DataFlowSolver> solver;
    std::optional<AffinePhaseFailure> circuitFailure;
    bool completed = false;
};

} // namespace mlir::quantum

#endif // QUANTUM_MLIR_DIALECT_QUANTUM_ANALYSIS_AFFINEPHASEANALYSIS_H

/// Declares circuit affine-phase analysis and observations.
///
/// @file

#ifndef QUANTUM_MLIR_DIALECT_QUANTUM_ANALYSIS_AFFINEPHASEANALYSIS_H
#define QUANTUM_MLIR_DIALECT_QUANTUM_ANALYSIS_AFFINEPHASEANALYSIS_H

#include "quantum-mlir/Dialect/QPU/IR/QPUOps.h"
#include "quantum-mlir/Dialect/Quantum/Analysis/AffinePhaseAnalysisState.h"

#include <llvm/ADT/DenseMap.h>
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

    /// Assigns an independent symbol to each quantum entry lane.
    ///
    /// Repeated calls reuse symbols. Unsupported boundaries allocate no
    /// symbols.
    llvm::FailureOr<llvm::SmallVector<AffineQuantumValueState>> seedEntry();

    /// Transfers alloc, split, merge, disposal, or return.
    ///
    /// Alloc uses symbolic lanes despite its known |0> initialization.
    /// Split takes contiguous slices; merge concatenates operand tuples.
    ///
    /// @pre Tuples correspond to quantum SSA operands in operand order.
    /// @retval failure Invalid operation, tuple dimensions, handles, or
    /// scope.
    llvm::FailureOr<llvm::SmallVector<AffineQuantumValueState>>
    transferBookkeeping(
        Operation* operation,
        llvm::ArrayRef<AffineLaneTuple> operands);

    /// Transfers X(p) = p XOR 1 and CNOT(c,t) = (c, t XOR c).
    /// SWAP(a,b) = (b,a) forwards the exchanged tuples.
    ///
    /// H overapproximates support with independent output symbols, reused per
    /// static result lane. Operand tuples follow quantum operand order.
    ///
    /// @retval failure Invalid operation, tuple dimensions, handles, or
    /// scope.
    llvm::FailureOr<llvm::SmallVector<AffineQuantumValueState>> transferGate(
        Operation* operation,
        llvm::ArrayRef<AffineLaneTuple> operands);

    /// Reads a quantum value in its lexical scope after solving the circuit.
    /// Arm values use formal inputs independent of caller restrictions.
    /// Failure exposes no supported prefix. Repeated queries do not re-solve.
    llvm::FailureOr<llvm::SmallVector<AffineQuantumValueState>>
    query(Value value);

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
    /// Prints analysis using IR-order value and symbol names.
    ///
    /// Counters include prior queries to this analysis instance.
    void print(llvm::raw_ostream &stream, size_t circuitIndex = 0);

    struct Statistics {
        /// Quantum program-point transfer attempts.
        size_t visits = 0;
        /// Semantic tuple/context updates.
        size_t stateChanges = 0;
        /// Public value lookups after successful solving.
        size_t lookups = 0;
    };
    /// Gets cumulative statistics for this analysis instance.
    Statistics getStatistics() const { return statistics; }

    const gf2::SymbolEnvironment &getEnvironment() const { return environment; }

private:
    friend class AffinePhaseDataFlow;
    const AffinePhaseLattice* lookupTuple(Value value) const;
    LogicalResult fail(Operation* operation, std::string reason);
    /// Validates operands and infers a complete tuple transfer.
    llvm::FailureOr<llvm::SmallVector<AffineQuantumValueState>>
    transferOperation(
        Operation* operation,
        llvm::ArrayRef<AffineLaneTuple> operands);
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
    gf2::SymbolEnvironment environment;
    AffinePhaseAnalysisStorage storage;
    std::unique_ptr<DataFlowSolver> solver;
    std::optional<AffinePhaseFailure> circuitFailure;
    bool completed = false;
    Statistics statistics;
};

} // namespace mlir::quantum

#endif // QUANTUM_MLIR_DIALECT_QUANTUM_ANALYSIS_AFFINEPHASEANALYSIS_H

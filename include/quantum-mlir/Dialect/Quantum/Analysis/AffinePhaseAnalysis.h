/// Declares circuit affine-phase analysis and observations.
///
/// @file

#ifndef QUANTUM_MLIR_DIALECT_QUANTUM_ANALYSIS_AFFINEPHASEANALYSIS_H
#define QUANTUM_MLIR_DIALECT_QUANTUM_ANALYSIS_AFFINEPHASEANALYSIS_H

#include "quantum-mlir/Dialect/QPU/IR/QPUOps.h"
#include "quantum-mlir/Dialect/Quantum/Analysis/AffinePhaseAnalysisState.h"

#include <llvm/ADT/DenseMap.h>
#include <llvm/ADT/SmallVector.h>
#include <llvm/ADT/StringRef.h>
#include <llvm/Support/raw_ostream.h>
#include <memory>
#include <mlir/Analysis/DataFlowFramework.h>
#include <optional>
#include <string>
#include <variant>

namespace mlir::quantum {

enum class AffinePhaseCoverage { Supported, Deferred, Ineligible };

/// Identifies a supported phase gate.
enum class AffinePhaseGateKind { Rz, T, Tdg, S };

struct RzPhaseMetadata {
    /// Borrowed Rz angle operand.
    Value theta;
};

struct TPhaseMetadata {
    /// Name of the native adjoint operation.
    llvm::StringRef adjointOperationName;
};

struct TdgPhaseMetadata {
    llvm::StringRef adjointOperationName;
};

/// Metadata for a native S gate.
struct SPhaseMetadata {};

/// Phase-gate metadata, preserving native gates and Rz angles.
using AffinePhaseGateMetadata = std::
    variant<RzPhaseMetadata, TPhaseMetadata, TdgPhaseMetadata, SPhaseMetadata>;

/// Classifies a verified phase operation.
///
/// @retval nullopt Null or unsupported operation.
std::optional<AffinePhaseGateKind> getAffinePhaseGateKind(Operation* operation);
/// Gets the native adjoint or borrowed Rz angle for a phase operation.
std::optional<AffinePhaseGateMetadata>
getAffinePhaseGateMetadata(Operation* operation);

struct AffinePhaseCoverageResult {
    AffinePhaseCoverage coverage;
    /// Borrowed offending operation; null on success or for a missing root.
    Operation* operation;
    std::string reason;
};

/// Borrowed phase site and input facts, valid until analysis or IR mutation.
struct AffinePhaseCandidate {
    Operation* operation;
    llvm::ArrayRef<AffineExprRef> predicates;
    const AffinePhaseRelationSnapshot* context;
};

struct AffinePhaseCandidateResult {
    AffinePhaseCoverageResult status;
    llvm::SmallVector<AffinePhaseCandidate> candidates;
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

/// Quantum results in operation-result order.
///
/// Failure returns no values. Successful disposal also returns no values.
struct AffineLaneTransferResult {
    AffinePhaseCoverageResult status;
    llvm::SmallVector<AffineQuantumValueState> values;
};

/// Read-only affine support analysis for one circuit.
///
/// @pre Single-threaded access; verified, fixed IR outliving this analysis.
/// Fresh symbols are stable per entry, alloc, or H result.
/// Expression handles may outlive the analysis.
class AffinePhaseAnalysis {
public:
    explicit AffinePhaseAnalysis(qpu::CircuitOp circuit);
    ~AffinePhaseAnalysis();

    /// Assigns an independent symbol to each quantum entry lane.
    ///
    /// Repeated calls reuse symbols. Unsupported boundaries allocate no
    /// symbols.
    AffineLaneTransferResult seedEntry();

    /// Transfers alloc, split, merge, disposal, or return.
    ///
    /// Alloc uses symbolic lanes despite its known |0> initialization.
    /// Split takes contiguous slices; merge concatenates operand tuples.
    ///
    /// @pre Tuples correspond to quantum SSA operands in operand order.
    /// @retval Ineligible Invalid operation, tuple dimensions, handles, or
    /// scope.
    AffineLaneTransferResult transferBookkeeping(
        Operation* operation,
        llvm::ArrayRef<AffineLaneTuple> operands);

    /// Transfers X(p) = p XOR 1 and CNOT(c,t) = (c, t XOR c).
    /// SWAP(a,b) = (b,a) forwards the exchanged tuples.
    ///
    /// H overapproximates support with independent output symbols, reused per
    /// static result lane. Operand tuples follow quantum operand order.
    ///
    /// @retval Ineligible Invalid operation, tuple dimensions, handles, or
    /// scope.
    AffineLaneTransferResult transferGate(
        Operation* operation,
        llvm::ArrayRef<AffineLaneTuple> operands);

    /// Reads a quantum value after solving the complete circuit once.
    /// Failure exposes no supported prefix. Repeated queries do not re-solve.
    AffineLaneTransferResult query(Value value);

    /// Collects borrowed phase sites from IR after successful convergence.
    /// Metadata is read from each operation; collection does not change facts.
    AffinePhaseCandidateResult collectPhaseCandidates();

    /// Solves once for fixed IR; unsupported structure or transfers fail.
    LogicalResult analyze();
    /// Gets the retained circuit execution failure without emitting
    /// diagnostics.
    const std::optional<AffinePhaseCoverageResult> &getFailure() const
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
    struct FreshLaneRecord {
        AffineLaneTuple lanes;
        /// Symbols in lane order, for stable printing.
        llvm::SmallVector<size_t> symbols;
    };
    friend class AffinePhaseDataFlow;
    const AffinePhaseValueBundle* lookupBundle(Value value) const;
    LogicalResult fail(AffinePhaseCoverageResult failure);
    /// Validates operands and dispatches a complete tuple transfer.
    AffineLaneTransferResult transferOperation(
        Operation* operation,
        llvm::ArrayRef<AffineLaneTuple> operands);
    AffinePhaseCoverageResult checkOperation(Operation* operation) const;
    AffinePhaseCoverageResult validateLaneOperands(
        Operation* operation,
        llvm::ArrayRef<AffineLaneTuple> operands) const;

    /// Gets stable symbols for an entry, allocation, or H result.
    AffineLaneTuple getOrCreateFreshLanes(Value value);

    qpu::CircuitOp circuit;
    gf2::SymbolEnvironment environment;
    AffinePhaseAnalysisStorage storage;
    llvm::DenseMap<Value, FreshLaneRecord> freshLanes;
    std::unique_ptr<DataFlowSolver> solver;
    std::optional<AffinePhaseCoverageResult> circuitFailure;
    bool completed = false;
    Statistics statistics;
};

} // namespace mlir::quantum

#endif // QUANTUM_MLIR_DIALECT_QUANTUM_ANALYSIS_AFFINEPHASEANALYSIS_H

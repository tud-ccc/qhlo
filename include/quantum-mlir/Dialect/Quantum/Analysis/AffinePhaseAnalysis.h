//===- AffinePhaseAnalysis.h - Circuit affine analysis entry ------*- C++
//-*-===//

#ifndef QUANTUM_MLIR_DIALECT_QUANTUM_ANALYSIS_AFFINEPHASEANALYSIS_H
#define QUANTUM_MLIR_DIALECT_QUANTUM_ANALYSIS_AFFINEPHASEANALYSIS_H

#include "quantum-mlir/Dialect/QPU/IR/QPUOps.h"
#include "quantum-mlir/Dialect/Quantum/Analysis/AffinePhaseAnalysisStorage.h"
#include "quantum-mlir/Dialect/Quantum/Analysis/affine/GF2AffineRelation.h"

#include <llvm/ADT/DenseMap.h>
#include <llvm/ADT/SmallVector.h>
#include <llvm/ADT/StringRef.h>
#include <llvm/Support/raw_ostream.h>
#include <memory>
#include <optional>
#include <string>
#include <variant>

namespace mlir::quantum {

enum class AffinePhaseCoverage { Supported, Deferred, Ineligible };
enum class AffineCacheState { NotRequested, Pending, Ready, Unsupported };

/// Support classification does not select a common phase arithmetic domain.
enum class AffinePhaseGateKind { Rz, T, Tdg, S };

struct RzPhaseMetadata {
    /// Actual SSA operand, without constant evaluation or native conversion.
    /// Borrowed from the IR; its lifetime is bounded by that IR's lifetime.
    Value theta;
};

struct TPhaseMetadata {
    /// Static operation name supplied by the existing AdjointTo trait.
    llvm::StringRef adjointOperationName;
};

struct TdgPhaseMetadata {
    llvm::StringRef adjointOperationName;
};

/// Native S identity for support/event tracking, not a T or Rz candidate.
struct SPhaseMetadata {};

/// Disjoint consumer payloads: native gates have no Rz angle representation.
/// This descriptor grants no cancellation, grouping, or rewriting permission.
using AffinePhaseGateMetadata = std::
    variant<RzPhaseMetadata, TPhaseMetadata, TdgPhaseMetadata, SPhaseMetadata>;

/// Read-only, local classification of verified phase operations. Null and
/// unsupported operations return nullopt. This does not establish support for
/// the containing circuit or callees and does not interpret angles or build
/// consumer metadata.
std::optional<AffinePhaseGateKind> getAffinePhaseGateKind(Operation* operation);
/// Preserve native kinds/adjoints and actual Rz operands separately. No angle
/// constants are synthesized, no IR is changed, and no gate families converted.
std::optional<AffinePhaseGateMetadata>
getAffinePhaseGateMetadata(Operation* operation);

struct AffinePhaseCoverageResult {
    AffinePhaseCoverage coverage;
    /// Null for supported coverage or a missing root, otherwise the circuit
    /// or offending op.
    /// This borrowed pointer has the same IR lifetime as the analysis root.
    Operation* operation;
    std::string reason;
};

/// Lane order is the Quantum register order. Expressions are immutable; split
/// and merge copy references, not expressions or independent value sets.
using AffineLaneTuple = llvm::SmallVector<AffineExprRef>;

/// One supported straight-line traversal. Its immutable relation snapshots the
/// independent coordinates needed by the collected events. Later append-only
/// scope growth leaves this signature and historical predicates meaningful.
struct AffinePhaseContext {
    qpu::CircuitOp circuit;
    gf2::GF2AffineRelation relation;
};

struct AffinePhaseEvent {
    /// Borrowed IR identities, as in metadata.theta; IR must outlive the event.
    Operation* operation;
    AffinePhaseGateMetadata metadata;
    AffineLaneTuple predicates;
    std::shared_ptr<const AffinePhaseContext> context;
    /// Position in the circuit's block, counting classical/bookkeeping ops.
    size_t position;
};

struct AffinePhaseEventCollection {
    std::shared_ptr<const AffinePhaseContext> context;
    llvm::SmallVector<AffinePhaseEvent> events;
};

struct AffinePhaseEventResult {
    AffinePhaseCoverageResult status;
    /// Absent for failure/defer; supported event-free circuits have a nonnull
    /// collection. External ownership may outlive the analysis, but not its IR.
    std::shared_ptr<const AffinePhaseEventCollection> collection;
};

/// Predicate-only observations, not phase equivalence or rewrite permissions.
/// Compare complete equal-width event tuples within the same context identity.
/// Native/Rz metadata stays distinct even if predicates compare equal.
/// An optional restriction is intersected with the shared context and must
/// have its exact signature. Proofs are conditional on those explicit facts;
/// they are recomputed per call and never establish permanent object identity.
/// Invalid events, lanes, scopes/signatures, or widths return failure, even for
/// bottom. Valid bottom contexts return Unreachable, not Proven.
llvm::FailureOr<gf2::PredicateProof> provePhasePredicatesEqual(
    const AffinePhaseEvent &left,
    const AffinePhaseEvent &right,
    const gf2::GF2AffineRelation* restriction = nullptr);
llvm::FailureOr<gf2::PredicateProof> provePhasePredicatesZero(
    const AffinePhaseEvent &event,
    const gf2::GF2AffineRelation* restriction = nullptr);

struct AffineQuantumValueState {
    /// Borrowed SSA identity; unlike the expression references, it requires
    /// the originating IR to remain alive.
    Value value;
    AffineLaneTuple lanes;
};

/// A whole helper result, not an SSA cache or lattice state. Non-supported
/// outcomes have no values. Supported empty values are valid for classical-only
/// entry seeding and terminal bookkeeping. Transfer helpers publish every
/// result jointly in operation-result order. A value query returns only its
/// requested state, after the entire producing tuple is ready.
struct AffineLaneTransferResult {
    AffinePhaseCoverageResult status;
    llvm::SmallVector<AffineQuantumValueState> values;
};

/// Circuit-scoped read-only analysis of verified IR. The circuit and its IR
/// must outlive this object and remain fixed for the entire session. Construct
/// a new analysis after mutation. Support checks run as operations are
/// analyzed; queries do not validate unrelated parts of the circuit. Returned
/// expression references may outlive this owner, as for its storage.
class AffinePhaseAnalysis {
public:
    explicit AffinePhaseAnalysis(qpu::CircuitOp circuit) : circuit(circuit) {}

    /// Seed every quantum entry argument, in argument order, omitting classical
    /// arguments. Each lane is a distinct independent symbol. Repeating this
    /// helper reuses the same references. Unsupported execution boundaries
    /// are reported before creating symbols.
    AffineLaneTransferResult seedEntry();

    /// Direct helpers for alloc/split/merge, deallocate, and qpu.return only.
    /// The operation must be directly in this circuit's body. Supply
    /// one tuple per quantum operand, in operand order, skipping classical
    /// operands. Callers bind these tuples to the operand SSA values;
    /// dimensions, null handles, and scope compatibility are checked here
    /// before transfer. No gate transfer, recursive value resolution, or
    /// scheduler is implied.
    ///
    /// Alloc is guaranteed |0> by the dialect, but deliberately receives fresh
    /// symbolic lanes. Recomputing one allocation reuses its original symbols.
    /// Split selects consecutive slices; merge concatenates operand tuples.
    /// Disposal/return validate inputs and produce no quantum value states.
    /// Helpers check only the supplied operation and lane tuples.
    AffineLaneTransferResult transferBookkeeping(
        Operation* operation,
        llvm::ArrayRef<AffineLaneTuple> operands);

    /// Direct X/CNOT/H transfers, with the same operand ordering and validation
    /// as the bookkeeping helper. X complements each lane. CNOT returns the
    /// unchanged control references first, then the lane-wise target XOR
    /// control tuple. No scalar broadcasting is used.
    ///
    /// H overapproximates support with fresh independent output lanes. Each
    /// static output/lane occurrence has a stable identity in this owner,
    /// reused on recomputation regardless of the incoming predicate encoding.
    /// Another H, lane, or owner has distinct symbols. This straight-line
    /// occurrence rule does not model dynamic loop iterations or gate calls.
    /// Existing predicates remain immutable as the scope grows. Unsupported
    /// helper kinds are deferred; invalid inputs return no partial results or
    /// fresh symbols. There is no recursive resolution, cache, or worklist.
    AffineLaneTransferResult transferGate(
        Operation* operation,
        llvm::ArrayRef<AffineLaneTuple> operands);

    /// Resolve one quantum SSA value on demand. Entry arguments and operation
    /// results must belong to this circuit's top-level block. The result has
    /// exactly the requested value when supported, and no values otherwise.
    /// Producers publish complete tuples atomically; siblings become ready
    /// together. Diagonals only forward support here; no phase events are
    /// built. Support is checked during dependency discovery; cache hits do
    /// not traverse the IR. Unrelated unsupported operations do not reject a
    /// query. Full analysis is required before circuit-wide conclusions.
    AffineLaneTransferResult query(Value value);
    /// A read-only cache inspection. Absence is NotRequested; Pending belongs
    /// to discovery/execution, never to the mathematical relation domain.
    /// A circuit coverage/scheduling failure reports Unsupported for its values
    /// and prevents partial ready facts from being returned. Invalid/foreign
    /// values are not cache keys and report NotRequested.
    AffineCacheState getCacheState(Value value) const;
    /// Synchronous, single-threaded cache reset. Keeps all freshness records,
    /// interned expressions and external references intact; it does not project
    /// coordinates or authorize IR mutation. Counters remain cumulative.
    void clearCache();

    /// Complete analysis and collect every eligible phase gate in block order.
    /// Repeated calls reuse the immutable retained collection.
    /// Events/contexts are owned separately from the recomputable SSA cache;
    /// clearCache preserves them. No phase grouping, movement, or rewrite is
    /// performed, and a zero Rz predicate does not imply its scalar phase can
    /// be discarded. Unsupported circuits publish no partial collection.
    AffinePhaseEventResult collectPhaseEvents();

    /// Resolve all quantum entries/results in IR order and collect events.
    /// Deferred/ineligible circuits publish no partial observations.
    AffinePhaseCoverageResult analyze();
    /// Complete analysis and print read-only observations. Values use block
    /// argument/operation/result positions; symbols are renamed by fresh origin
    /// in IR order, not by allocation order. Counters describe actual queries
    /// and may differ for sessions with different preceding demand histories.
    void print(llvm::raw_ostream &stream, size_t circuitIndex = 0);

    struct Statistics {
        /// Producer transfer attempts, including circuit entry seeding.
        size_t visits = 0;
        /// Deduplicated ready-queue insertions.
        size_t workItems = 0;
        /// Valid ready value queries.
        size_t cacheHits = 0;
        /// Valid queries requiring dependency resolution.
        size_t cacheMisses = 0;
        /// Producer bundles, including circuit entry, rather than SSA values.
        size_t peakCacheSize = 0;
        /// Current retained collection, unchanged by SSA cache clearing.
        size_t phaseEvents = 0;
        size_t phasePredicateReferences = 0;
        size_t uniquePhasePredicates = 0;
    };
    Statistics getStatistics() const { return statistics; }

    const gf2::SymbolEnvironment &getEnvironment() const { return environment; }

private:
    struct FreshLaneRecord {
        AffineLaneTuple lanes;
        /// Coordinates created for this origin, for stable diagnostic naming.
        llvm::SmallVector<size_t> symbols;
    };
    struct CacheEntry {
        AffineCacheState state = AffineCacheState::Pending;
        llvm::SmallVector<AffineQuantumValueState> values;
        llvm::SmallVector<Operation*> dependencies;
        llvm::SmallVector<Operation*> dependents;
        size_t unresolved = 0;
    };
    Operation* getProducer(Value value) const;
    AffineLaneTransferResult failScheduling(AffinePhaseCoverageResult failure);
    AffineLaneTransferResult executeProducer(Operation* operation);
    AffinePhaseCoverageResult checkOperation(Operation* operation) const;
    AffinePhaseCoverageResult analyzeOperations();
    AffinePhaseCoverageResult validateLaneOperands(
        Operation* operation,
        llvm::ArrayRef<AffineLaneTuple> operands) const;

    /// Entry/allocation/H freshness records survive later SSA cache
    /// recomputation. SSA identities name static occurrences here, not semantic
    /// relation keys. These are not a general value-state cache or worklist.
    AffineLaneTuple getOrCreateFreshLanes(Value value);
    bool hasCompatibleFreshLanes(Value value) const;

    qpu::CircuitOp circuit;
    gf2::SymbolEnvironment environment;
    AffinePhaseAnalysisStorage storage;
    llvm::DenseMap<Value, FreshLaneRecord> freshLanes;
    llvm::DenseMap<Operation*, CacheEntry> cache;
    std::optional<AffinePhaseCoverageResult> circuitFailure;
    std::shared_ptr<const AffinePhaseEventCollection> retainedEvents;
    bool completed = false;
    Statistics statistics;
};

} // namespace mlir::quantum

#endif // QUANTUM_MLIR_DIALECT_QUANTUM_ANALYSIS_AFFINEPHASEANALYSIS_H

//===- GF2AffineRelation.h - Affine relation domain --------------*- C++
//-*-===//

#ifndef QUANTUM_MLIR_DIALECT_QUANTUM_ANALYSIS_AFFINE_GF2AFFINERELATION_H
#define QUANTUM_MLIR_DIALECT_QUANTUM_ANALYSIS_AFFINE_GF2AFFINERELATION_H

#include "quantum-mlir/Dialect/Quantum/Analysis/affine/AffineExpr.h"

#include <cstddef>
#include <llvm/ADT/ArrayRef.h>
#include <llvm/ADT/SmallVector.h>
#include <llvm/Support/LogicalResult.h>
#include <optional>

namespace mlir::quantum::gf2 {

/// Fixed ordered interface over a subset of one symbolic environment. Inputs
/// precede outputs in the formal coordinate order. Each symbol may occur only
/// once; scope extension does not add coordinates to an existing signature.
class RelationSignature {
public:
    static llvm::FailureOr<RelationSignature> create(
        const SymbolEnvironment &environment,
        llvm::ArrayRef<size_t> inputSymbols,
        llvm::ArrayRef<size_t> outputSymbols);

    const SymbolEnvironment &getEnvironment() const { return environment; }
    size_t getNumInputs() const { return numInputs; }
    size_t getNumOutputs() const { return symbols.size() - numInputs; }
    size_t getNumCoordinates() const { return symbols.size(); }
    llvm::ArrayRef<size_t> getSymbols() const { return symbols; }
    llvm::ArrayRef<size_t> getInputSymbols() const
    { return getSymbols().take_front(numInputs); }
    llvm::ArrayRef<size_t> getOutputSymbols() const
    { return getSymbols().drop_front(numInputs); }

    /// Compatibility requires the same scope and the same ordered partition.
    bool operator==(const RelationSignature &other) const;

private:
    RelationSignature(
        const SymbolEnvironment &environment,
        llvm::ArrayRef<size_t> inputSymbols,
        llvm::ArrayRef<size_t> outputSymbols);

    SymbolEnvironment environment;
    size_t numInputs;
    llvm::SmallVector<size_t> symbols;
};

/// Joint generator form x = b XOR Gη in signature slot order (inputs, outputs).
/// directions[j] is column j of G, shared by every coordinate of x. Parameters
/// η are independent Boolean choices local to this form, not environment symbol
/// IDs. Creation permits redundant directions;
/// conversion from canonical constraints produces an independent basis.
/// Bottom has no base point. A base point with no directions is a singleton,
/// including the unique empty tuple in zero dimensions.
class AffineGeneratorForm {
public:
    static AffineGeneratorForm bottom(const RelationSignature &signature);
    static llvm::FailureOr<AffineGeneratorForm> create(
        const RelationSignature &signature,
        Vector basePoint,
        llvm::ArrayRef<Vector> directions);

    const RelationSignature &getSignature() const { return signature; }
    bool isBottom() const { return !basePoint.has_value(); }
    /// Null only for bottom; a zero-dimensional singleton has a valid point.
    const Vector* getBasePoint() const
    { return basePoint ? &*basePoint : nullptr; }
    llvm::ArrayRef<Vector> getDirections() const { return directions; }
    size_t getNumParameters() const { return directions.size(); }

private:
    AffineGeneratorForm(
        const RelationSignature &signature,
        std::optional<Vector> basePoint,
        llvm::ArrayRef<Vector> directions);

    RelationSignature signature;
    std::optional<Vector> basePoint;
    llvm::SmallVector<Vector> directions;
};

/// A proof concerns only the current relation. NotProven means the predicate
/// does not hold at every reachable point; it need not be false everywhere.
/// Unreachable is distinct from a reachable proof, including for constants.
enum class PredicateProof { Proven, NotProven, Unreachable };

struct AffineRelationApplication;

/// Affine KS relation with canonical constraints. Public predicates are affine
/// expressions interpreted as equal to zero; no packed rows are exposed.
/// Every instance is initialized, including top and unreachable bottom.
/// Invalid dimensions, unlisted symbols, or incompatible scopes/signatures
/// return failure, whereas an inconsistent system successfully yields bottom.
class GF2AffineRelation {
public:
    static GF2AffineRelation top(const RelationSignature &signature);
    static GF2AffineRelation bottom(const RelationSignature &signature);
    /// Identity requires equally many input and output slots and pairs them
    /// by position, not by their environment symbol indices.
    static llvm::FailureOr<GF2AffineRelation>
    identity(const RelationSignature &signature);
    static llvm::FailureOr<GF2AffineRelation> fromEquations(
        const RelationSignature &signature,
        llvm::ArrayRef<AffineExpr> equations);
    static GF2AffineRelation fromGenerators(const AffineGeneratorForm &form);

    /// Parameterize the entire input/output tuple with one shared independent
    /// basis. Conversions are computed on demand; no dual cache is retained.
    AffineGeneratorForm toGenerators() const;

    const RelationSignature &getSignature() const { return signature; }
    bool isBottom() const { return unreachable; }
    bool isTop() const { return !unreachable && constraints.getNumRows() == 0; }
    size_t getNumConstraints() const { return constraints.getNumRows(); }
    /// Returns independent canonical equations in pivot order. Top has no
    /// equations; bottom has the single equation one = zero.
    llvm::SmallVector<AffineExpr> getConstraints() const;

    /// Point tuples use signature slot order, not environment symbol order.
    /// Arity is checked even for top and bottom, including empty tuples.
    llvm::FailureOr<bool>
    contains(llvm::ArrayRef<bool> inputs, llvm::ArrayRef<bool> outputs) const;

    llvm::FailureOr<GF2AffineRelation>
    intersect(const GF2AffineRelation &other) const;
    /// Domain join is the smallest affine relation containing both operands.
    /// As with intersection, signatures must match exactly.
    llvm::FailureOr<GF2AffineRelation>
    join(const GF2AffineRelation &other) const;
    /// Existentially remove all but the selected input/output slots. Indices
    /// are local to each original input/output list, not environment symbols.
    /// The returned signature explicitly maps the retained original symbols
    /// in the requested order, preserving their input/output partition. Empty
    /// lists are valid; duplicate or out-of-range slots return failure even
    /// for bottom. This operation never extends or shrinks the environment.
    llvm::FailureOr<GF2AffineRelation> project(
        llvm::ArrayRef<size_t> inputSlots,
        llvm::ArrayRef<size_t> outputSlots) const;
    /// Execution-order composition: (this ; next)(X,Y) = exists U.
    /// this(X,U) AND next(U,Y). Intermediate output/input slots pair by
    /// position and must have equal arity; their scopes and symbol IDs need
    /// not match. Result input/output slots explicitly name X/Y in that order
    /// and must have the corresponding outer arities. All other coordinate
    /// identities are local to each occurrence, even for self-composition.
    /// Fresh temporary coordinates are eliminated without extending any
    /// caller environment. Invalid arities fail even for bottom; a valid
    /// composition with no satisfying intermediate tuple returns bottom.
    llvm::FailureOr<GF2AffineRelation> compose(
        const GF2AffineRelation &next,
        const RelationSignature &resultSignature) const;
    /// Apply R(X,Y) to X=incoming(C) under callerContext(C). All caller
    /// coordinates, including history, are retained in their signature order
    /// (inputs then outputs). Incoming predicates must use that context's
    /// environment and listed symbols. The explicit result signature maps C
    /// to its input slots and Y to its output slots, with matching arities.
    /// Returns exactly callerContext(C) AND R(incoming(C),Y), including input
    /// restrictions or bottom. Invalid arguments fail even for bottom.
    /// No supplied environment is extended or otherwise mutated.
    llvm::FailureOr<AffineRelationApplication> apply(
        llvm::ArrayRef<AffineExpr> incoming,
        const GF2AffineRelation &callerContext,
        const RelationSignature &resultSignature) const;
    llvm::FailureOr<GF2AffineRelation> restrict(
        llvm::ArrayRef<AffineExpr> equations) const;

    /// Canonical representative modulo this relation's equations, eliminating
    /// pivot coordinates in signature order (inputs, then outputs). For one
    /// reachable context, two predicates normalize alike iff they agree at
    /// every point. The result is meaningful only under that context; growing
    /// the relation can invalidate it. Bottom returns an empty optional, not
    /// a predicate. No semantic interning or query cache is maintained.
    /// Predicates must have this environment and use only signature symbols;
    /// invalid arguments fail even for bottom. Results retain the environment.
    llvm::FailureOr<std::optional<AffineExpr>>
    normalize(const AffineExpr &predicate) const;
    /// Prove predicate = 0 or left = right over this relation. Both queries
    /// use normalize's validation and distinguish unreachable from proven.
    llvm::FailureOr<PredicateProof>
    proveZero(const AffineExpr &predicate) const;
    llvm::FailureOr<PredicateProof>
    proveEqual(const AffineExpr &left, const AffineExpr &right) const;

    /// Exact semantic equality for a fixed signature. Incompatible interfaces
    /// compare unequal; align them explicitly before comparison/intersection.
    bool operator==(const GF2AffineRelation &other) const;

private:
    GF2AffineRelation(
        const RelationSignature &signature,
        Matrix constraints,
        bool unreachable);
    static GF2AffineRelation
    canonicalize(const RelationSignature &signature, Matrix equations);

    RelationSignature signature;
    Matrix constraints;
    bool unreachable;
};

/// Conditional output expressions in one fresh scope per application. The
/// callerSymbols map result-relation input slots to coordinates here, retaining
/// their original values rather than reparameterizing them. localSymbols are
/// fresh independent choices shared across every output expression. These
/// expressions describe outputs only for caller tuples admitted by the joint
/// relation; they must not be used to discard its caller constraints.
struct AffineOutputParameterization {
    SymbolEnvironment environment;
    llvm::SmallVector<size_t> callerSymbols;
    llvm::SmallVector<size_t> localSymbols;
    llvm::SmallVector<AffineExpr> outputs;
};

struct AffineRelationApplication {
    /// Inputs retain all caller coordinates; outputs name the applied tuple.
    /// Projecting to all input slots and no outputs gives the path's exact
    /// caller constraints, in the result signature's environment.
    GF2AffineRelation relation;
    /// Absent exactly for bottom, including when the output arity is zero.
    std::optional<AffineOutputParameterization> parameterization;
};

} // namespace mlir::quantum::gf2

#endif // QUANTUM_MLIR_DIALECT_QUANTUM_ANALYSIS_AFFINE_GF2AFFINERELATION_H

/// Declares joint affine relations over GF(2).
///
/// @file

#ifndef QUANTUM_MLIR_DIALECT_QUANTUM_ANALYSIS_AFFINE_GF2AFFINERELATION_H
#define QUANTUM_MLIR_DIALECT_QUANTUM_ANALYSIS_AFFINE_GF2AFFINERELATION_H

#include "quantum-mlir/Dialect/Quantum/Analysis/affine/AffineExpr.h"

#include <cstddef>
#include <llvm/ADT/ArrayRef.h>
#include <llvm/ADT/SmallVector.h>
#include <llvm/Support/LogicalResult.h>
#include <optional>

namespace mlir::quantum::gf2 {

/// Fixed coordinate signature (inputs, outputs) within one scope.
///
/// Symbols are unique and ordered. Scope extension preserves the signature.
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

    /// Compares scope and ordered input/output partitions.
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

/// Joint parameterization x = b XOR G eta in signature order.
///
/// Each direction is a column of G; eta contains independent local Boolean
/// parameters. Redundant directions are permitted.
/// Bottom has no base point. Zero directions describe a singleton, also in 0D.
class AffineGeneratorForm {
public:
    static AffineGeneratorForm bottom(const RelationSignature &signature);
    static llvm::FailureOr<AffineGeneratorForm> create(
        const RelationSignature &signature,
        Vector basePoint,
        llvm::ArrayRef<Vector> directions);

    const RelationSignature &getSignature() const { return signature; }
    bool isBottom() const { return !basePoint.has_value(); }
    /// Gets the base point; null exactly for bottom.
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

/// Predicate validity in the current relation.
///
/// NotProven admits a counterexample in the relation. Unreachable denotes
/// bottom.
enum class PredicateProof { Proven, NotProven, Unreachable };

struct AffineRelationApplication;

/// Affine relation R(X,Y) represented by canonical equations p(X,Y) = 0.
///
/// Top and bottom are initialized relations. Inconsistent equations yield
/// bottom. Invalid dimensions, symbols, or signatures fail, including on top
/// and bottom. Operations preserve supplied environments.
class GF2AffineRelation {
public:
    static GF2AffineRelation top(const RelationSignature &signature);
    static GF2AffineRelation bottom(const RelationSignature &signature);
    /// Constructs I(X,Y) = (X = Y), pairing slots by position.
    ///
    /// @retval failure Input and output arities differ.
    static llvm::FailureOr<GF2AffineRelation>
    identity(const RelationSignature &signature);
    static llvm::FailureOr<GF2AffineRelation> fromEquations(
        const RelationSignature &signature,
        llvm::ArrayRef<AffineExpr> equations);
    static GF2AffineRelation fromGenerators(const AffineGeneratorForm &form);

    /// Computes a shared independent generator basis for the complete tuple.
    AffineGeneratorForm toGenerators() const;

    const RelationSignature &getSignature() const { return signature; }
    bool isBottom() const { return unreachable; }
    bool isTop() const { return !unreachable && constraints.getNumRows() == 0; }
    size_t getNumConstraints() const { return constraints.getNumRows(); }
    /// Gets independent equations in pivot order.
    ///
    /// Top has no equations; bottom has the equation 1 = 0.
    llvm::SmallVector<AffineExpr> getConstraints() const;

    /// Tests membership using input/output slot order.
    ///
    /// @retval failure Tuple arities differ from the signature.
    llvm::FailureOr<bool>
    contains(llvm::ArrayRef<bool> inputs, llvm::ArrayRef<bool> outputs) const;

    /// Computes the intersection. Signatures must match.
    llvm::FailureOr<GF2AffineRelation>
    intersect(const GF2AffineRelation &other) const;
    /// Computes the affine hull of this and other.
    ///
    /// @retval failure Signatures differ.
    llvm::FailureOr<GF2AffineRelation>
    join(const GF2AffineRelation &other) const;
    /// Projects onto the selected input/output slots in the requested order.
    ///
    /// Omitted coordinates are existentially quantified. Empty selections are
    /// valid; retained symbols keep their input/output partition and
    /// environment.
    ///
    /// @retval failure Duplicate or out-of-range slots.
    llvm::FailureOr<GF2AffineRelation> project(
        llvm::ArrayRef<size_t> inputSlots,
        llvm::ArrayRef<size_t> outputSlots) const;
    /// Computes (this ; next)(X,Y) = exists U: this(X,U) AND next(U,Y).
    ///
    /// Intermediate slots pair by position across scopes. Other coordinates are
    /// local to each occurrence, including self-composition. Temporary
    /// coordinates are eliminated; resultSignature names the outer X/Y slots.
    ///
    /// @retval failure Intermediate or result arities do not match.
    llvm::FailureOr<GF2AffineRelation> compose(
        const GF2AffineRelation &next,
        const RelationSignature &resultSignature) const;
    /// Computes callerContext(C) AND R(incoming(C), Y).
    ///
    /// All caller/history coordinates C are retained in signature order.
    /// resultSignature partitions (C,Y); incoming uses callerContext's scope
    /// and listed symbols. Caller restrictions remain in the returned relation.
    ///
    /// @retval failure Invalid predicates, scope, signature, or arities.
    llvm::FailureOr<AffineRelationApplication> apply(
        llvm::ArrayRef<AffineExpr> incoming,
        const GF2AffineRelation &callerContext,
        const RelationSignature &resultSignature) const;
    /// Adds equations p = 0 by intersection.
    llvm::FailureOr<GF2AffineRelation> restrict(
        llvm::ArrayRef<AffineExpr> equations) const;

    /// Reduces a predicate modulo this relation, eliminating pivots in slot
    /// order.
    ///
    /// For reachable R, N(p) = N(q) iff R implies p = q. Results are valid only
    /// under R; growing R can invalidate them. Predicates use this scope's
    /// listed symbols.
    ///
    /// @retval nullopt The relation is bottom.
    /// @retval failure Invalid predicate scope or symbols.
    llvm::FailureOr<std::optional<AffineExpr>>
    normalize(const AffineExpr &predicate) const;
    /// Tests whether this relation implies predicate = 0.
    ///
    /// @retval failure Invalid predicate scope or symbols.
    /// @retval Unreachable The relation is bottom.
    llvm::FailureOr<PredicateProof>
    proveZero(const AffineExpr &predicate) const;
    /// Tests whether this relation implies left = right.
    /// @copydetails proveZero
    llvm::FailureOr<PredicateProof>
    proveEqual(const AffineExpr &left, const AffineExpr &right) const;

    /// Compares relations semantically. Different signatures compare unequal.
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

/// Output expressions in a fresh scope for one relation application.
///
/// callerSymbols[i] names caller input slot i in this scope. localSymbols are
/// independent choices shared by all outputs. Outputs are conditional on the
/// joint relation; its caller constraints must also be retained.
struct AffineOutputParameterization {
    SymbolEnvironment environment;
    llvm::SmallVector<size_t> callerSymbols;
    llvm::SmallVector<size_t> localSymbols;
    llvm::SmallVector<AffineExpr> outputs;
};

struct AffineRelationApplication {
    /// Inputs retain caller/history coordinates; outputs name the applied
    /// tuple. Projecting away outputs yields the exact caller constraints.
    GF2AffineRelation relation;
    /// Absent exactly for bottom, including zero-output applications.
    std::optional<AffineOutputParameterization> parameterization;
};

} // namespace mlir::quantum::gf2

#endif // QUANTUM_MLIR_DIALECT_QUANTUM_ANALYSIS_AFFINE_GF2AFFINERELATION_H

/// Declares scoped affine expressions over GF(2).
///
/// @file

#ifndef QUANTUM_MLIR_DIALECT_QUANTUM_ANALYSIS_AFFINE_AFFINEEXPR_H
#define QUANTUM_MLIR_DIALECT_QUANTUM_ANALYSIS_AFFINE_AFFINEEXPR_H

#include "quantum-mlir/Dialect/Quantum/Analysis/affine/GF2Backend.h"

#include <cstddef>
#include <llvm/ADT/ArrayRef.h>
#include <llvm/ADT/Hashing.h>
#include <llvm/Support/LogicalResult.h>
#include <memory>

namespace mlir::quantum::gf2 {

/// Shared, append-only coordinate space.
///
/// Symbol identity is (scope, index). Copies share the scope; construction
/// creates an independent scope. Single-threaded extension preserves existing
/// symbols.
class SymbolEnvironment {
public:
    SymbolEnvironment();
    SymbolEnvironment(const SymbolEnvironment &) = default;
    SymbolEnvironment &operator=(const SymbolEnvironment &) = default;

    size_t getNumSymbols() const;
    size_t addSymbol();
    bool operator==(const SymbolEnvironment &other) const;
    /// Hashes scope identity; extension preserves the hash.
    friend llvm::hash_code hash_value(const SymbolEnvironment &environment);

private:
    struct State;
    std::shared_ptr<State> state;
};

/// Immutable parity p(x) = a.x XOR b over one symbolic environment.
///
/// Missing high coefficients are zero, including later scope extensions.
/// Operations preserve their operands and environments.
class AffineExpr {
public:
    static AffineExpr zero(const SymbolEnvironment &environment);
    static AffineExpr one(const SymbolEnvironment &environment);
    static llvm::FailureOr<AffineExpr>
    variable(const SymbolEnvironment &environment, size_t symbol);
    static llvm::FailureOr<AffineExpr> fromCoefficients(
        const SymbolEnvironment &environment,
        Vector coefficients,
        bool constant = false);

    const SymbolEnvironment &getEnvironment() const { return environment; }
    const Vector &getCoefficients() const { return coefficients; }
    bool getConstant() const { return constant; }
    llvm::FailureOr<bool> getCoefficient(size_t symbol) const;

    /// Computes this XOR other.
    ///
    /// @retval failure The scopes differ, including for constants.
    llvm::FailureOr<AffineExpr> xorWith(const AffineExpr &other) const;
    /// Compares scope, coefficients, and constant, ignoring trailing zeros.
    bool operator==(const AffineExpr &other) const;

    /// Substitutes x[i] = replacements[i] in the target scope.
    ///
    /// The replacement prefix must cover every nonzero coefficient.
    /// Constants and repeated replacements are permitted.
    ///
    /// @retval failure A coefficient is uncovered or a replacement has the
    /// wrong scope.
    llvm::FailureOr<AffineExpr> substitute(
        const SymbolEnvironment &target,
        llvm::ArrayRef<AffineExpr> replacements) const;

    /// Renames x[i] to target[mapping[i]].
    ///
    /// The mapping prefix must cover every nonzero coefficient.
    ///
    /// @retval failure Mapping is noninjective, incomplete, or out of range.
    llvm::FailureOr<AffineExpr> translate(
        const SymbolEnvironment &target,
        llvm::ArrayRef<size_t> mapping) const;

private:
    AffineExpr(
        const SymbolEnvironment &environment,
        Vector coefficients,
        bool constant);

    SymbolEnvironment environment;
    Vector coefficients;
    bool constant;
};

} // namespace mlir::quantum::gf2

#endif // QUANTUM_MLIR_DIALECT_QUANTUM_ANALYSIS_AFFINE_AFFINEEXPR_H

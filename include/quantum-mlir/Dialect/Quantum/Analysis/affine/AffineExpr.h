//===- AffineExpr.h - Symbolic GF(2) expressions -----------------*- C++
//-*-===//

#ifndef QUANTUM_MLIR_DIALECT_QUANTUM_ANALYSIS_AFFINE_AFFINEEXPR_H
#define QUANTUM_MLIR_DIALECT_QUANTUM_ANALYSIS_AFFINE_AFFINEEXPR_H

#include "quantum-mlir/Dialect/Quantum/Analysis/affine/GF2Backend.h"

#include <cstddef>
#include <llvm/ADT/ArrayRef.h>
#include <llvm/ADT/Hashing.h>
#include <llvm/Support/LogicalResult.h>
#include <memory>

namespace mlir::quantum::gf2 {

/// A scoped, append-only coordinate space. Copies share one scope and its
/// extension counter; separate constructions create independent scopes.
/// A symbol's identity is the pair (scope, coordinate index), not its index
/// alone. Expressions keep the scope alive without a global identifier table.
/// Extension is single-threaded and never reorders or reuses coordinates.
class SymbolEnvironment {
public:
    SymbolEnvironment();
    SymbolEnvironment(const SymbolEnvironment &) = default;
    SymbolEnvironment &operator=(const SymbolEnvironment &) = default;

    size_t getNumSymbols() const;
    size_t addSymbol();
    bool operator==(const SymbolEnvironment &other) const;
    /// Hash scope identity only; append-only extension leaves this unchanged.
    friend llvm::hash_code hash_value(const SymbolEnvironment &environment);

private:
    struct State;
    std::shared_ptr<State> state;
};

/// Immutable affine parity with an explicit constant. Missing high coefficients
/// are zero, including coordinates appended after this expression was created.
/// Operations return new values and never modify operands or environments.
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

    /// XOR requires the same scope, even for constants. Structural equality
    /// likewise distinguishes unrelated scopes and ignores trailing zeros.
    llvm::FailureOr<AffineExpr> xorWith(const AffineExpr &other) const;
    bool operator==(const AffineExpr &other) const;

    /// Replace source coordinate i with replacements[i] in the target scope.
    /// Replacements describe a source-coordinate prefix and must cover every
    /// nonzero coefficient; all entries must belong to the target scope.
    /// Many-to-one and constant substitutions are intentional and permitted.
    llvm::FailureOr<AffineExpr> substitute(
        const SymbolEnvironment &target,
        llvm::ArrayRef<AffineExpr> replacements) const;

    /// Rename source coordinate i to target coordinate mapping[i]. The map
    /// must be injective, contain valid target indices, and cover every nonzero
    /// coefficient. It may cover a prefix predating later source extensions.
    /// Use substitution, not renaming, to intentionally identify coordinates.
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

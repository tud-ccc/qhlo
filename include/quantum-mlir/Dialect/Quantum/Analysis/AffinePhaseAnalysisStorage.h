/// Declares circuit expression storage.
///
/// @file

#ifndef QUANTUM_MLIR_DIALECT_QUANTUM_ANALYSIS_AFFINEPHASEANALYSISSTORAGE_H
#define QUANTUM_MLIR_DIALECT_QUANTUM_ANALYSIS_AFFINEPHASEANALYSISSTORAGE_H

#include "quantum-mlir/Dialect/Quantum/Analysis/affine/AffineExpr.h"

#include <cstddef>
#include <memory>
#include <unordered_set>

namespace mlir::quantum {

/// Shared immutable affine expression and its symbolic environment.
///
/// Pointer identity denotes structural sharing within one intern table.
/// Handles may outlive the table.
using AffineExprRef = std::shared_ptr<const gf2::AffineExpr>;

/// Single-threaded expression interning for one circuit analysis.
///
/// Entries remain owned until storage destruction; handles extend their
/// lifetime. Separate tables have independent sharing identities.
class AffinePhaseAnalysisStorage {
public:
    struct Statistics {
        size_t internRequests;
        size_t internHits;
        size_t uniqueExpressions;
    };

    AffinePhaseAnalysisStorage() = default;
    AffinePhaseAnalysisStorage(const AffinePhaseAnalysisStorage &) = delete;
    AffinePhaseAnalysisStorage &
    operator=(const AffinePhaseAnalysisStorage &) = delete;
    AffinePhaseAnalysisStorage(AffinePhaseAnalysisStorage &&) = delete;
    AffinePhaseAnalysisStorage &
    operator=(AffinePhaseAnalysisStorage &&) = delete;

    /// Interns an expression by (scope, canonical coefficients, constant).
    ///
    /// @post Equal keys in this table yield the same handle.
    /// Scopes are preserved on insertion.
    AffineExprRef intern(const gf2::AffineExpr &expression);
    Statistics getStatistics() const;

private:
    struct ExpressionHash {
        using is_transparent = void;
        size_t operator()(const gf2::AffineExpr &expression) const;
        size_t operator()(const AffineExprRef &expression) const
        { return (*this)(*expression); }
    };
    struct ExpressionEqual {
        using is_transparent = void;
        bool
        operator()(const AffineExprRef &left, const AffineExprRef &right) const
        { return *left == *right; }
        bool operator()(const AffineExprRef &left, const gf2::AffineExpr &right)
            const
        { return *left == right; }
        bool operator()(const gf2::AffineExpr &left, const AffineExprRef &right)
            const
        { return left == *right; }
    };

    std::unordered_set<AffineExprRef, ExpressionHash, ExpressionEqual>
        expressions;
    size_t internRequests = 0;
    size_t internHits = 0;
};

} // namespace mlir::quantum

#endif // QUANTUM_MLIR_DIALECT_QUANTUM_ANALYSIS_AFFINEPHASEANALYSISSTORAGE_H

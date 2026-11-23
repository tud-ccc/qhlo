//===- AffinePhaseAnalysisStorage.h - Circuit expression storage --*- C++
//-*-===//

#ifndef QUANTUM_MLIR_DIALECT_QUANTUM_ANALYSIS_AFFINEPHASEANALYSISSTORAGE_H
#define QUANTUM_MLIR_DIALECT_QUANTUM_ANALYSIS_AFFINEPHASEANALYSISSTORAGE_H

#include "quantum-mlir/Dialect/Quantum/Analysis/affine/AffineExpr.h"

#include <cstddef>
#include <memory>
#include <unordered_set>

namespace mlir::quantum {

/// Immutable shared value, not a semantic equality token. Pointer equality
/// means structural identity only within the storage that interned it.
/// Retaining a reference keeps the expression and its environment alive even
/// after that storage is destroyed. No MLIR object is retained by this handle.
using AffineExprRef = std::shared_ptr<const gf2::AffineExpr>;

/// One owner per circuit analysis. Each instance has an independent table;
/// separate instances may store distinct objects for structurally equal values.
/// All represented scopes are retained through the expressions themselves.
/// No scope is translated or identified implicitly on insertion.
///
/// The table keeps every interned expression alive until owner destruction.
/// External handles can extend individual expression lifetimes; the last
/// reference release runs normal C++ destructors, including vector storage and
/// shared environment ownership. There is no arena, global table, or eviction.
/// This single-threaded storage is separate from future SSA caches and events.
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

    /// Intern the complete structural key (scope, canonical coefficients,
    /// constant). Hash collisions are resolved by AffineExpr::operator==.
    /// Unrelated scopes are valid distinct keys. Values from another owner
    /// may be explicitly re-interned here; sharing is local to this table.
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

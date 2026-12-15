/// Composition and identity queries for checked, static quantum references.
#ifndef QUANTUM_MLIR_FRONTEND_QASM_SEMA_REFERENCEANALYSIS_H
#define QUANTUM_MLIR_FRONTEND_QASM_SEMA_REFERENCEANALYSIS_H

#include "qasm/ast/Reference.h"

#include <optional>

namespace quantum::frontend {
namespace ast {
struct Expr;
} // namespace ast
struct IndexSelection {
    int64_t start;
    int64_t stride;
    uint64_t count;
};

enum class ReferenceRelation { Disjoint, Overlapping, Unknown };

/// Resolve a possibly negative index within a supported static extent.
std::optional<uint64_t> normalizeIndex(int64_t index, uint64_t extent);

std::optional<ast::ReferenceLocation>
resolveElement(const ast::ReferenceView &view, uint64_t position);

/// Select logical positions without enumerating the referenced qubits.
std::optional<ast::ReferenceView> selectReference(
    const ast::ReferenceView &view,
    int64_t start,
    int64_t stride,
    uint64_t count);

bool appendReference(
    ast::ReferenceView &target,
    const ast::ReferenceView &source);
ReferenceRelation
compareLocations(ast::ReferenceLocation lhs, ast::ReferenceLocation rhs);
ReferenceRelation
compareOverlap(const ast::ReferenceView &lhs, const ast::ReferenceView &rhs);
/// Compare checked quantum references in one broadcast lane; scalars repeat.
ReferenceRelation
compareBroadcastOverlap(const ast::Expr &lhs, const ast::Expr &rhs);
ReferenceRelation internalOverlap(const ast::ReferenceView &view);
} // namespace quantum::frontend
#endif

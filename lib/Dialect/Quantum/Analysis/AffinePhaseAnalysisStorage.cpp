/// Implements circuit expression storage.
///
/// @file

#include "quantum-mlir/Dialect/Quantum/Analysis/AffinePhaseAnalysisStorage.h"

#include <cassert>
#include <llvm/ADT/Hashing.h>

namespace mlir::quantum {

size_t AffinePhaseAnalysisStorage::ExpressionHash::operator()(
    const gf2::AffineExpr &expression) const
{
    const auto &coefficients = expression.getCoefficients();
    auto hash = llvm::hash_combine(
        expression.getEnvironment(),
        coefficients.getSize(),
        expression.getConstant());
    // Hash canonical coefficients through the backend's value API.
    for (size_t i = 0; i < coefficients.getSize(); ++i) {
        auto bit = coefficients.getBit(i);
        assert(llvm::succeeded(bit) && "Coefficient index is in bounds");
        if (*bit) hash = llvm::hash_combine(hash, i);
    }
    return static_cast<size_t>(hash);
}

AffineExprRef
AffinePhaseAnalysisStorage::intern(const gf2::AffineExpr &expression)
{
    ++internRequests;
    // Avoid allocation on an intern hit.
    auto found = expressions.find(expression);
    if (found != expressions.end()) {
        ++internHits;
        return *found;
    }
    auto owned = std::make_shared<const gf2::AffineExpr>(expression);
    expressions.insert(owned);
    return owned;
}

AffinePhaseAnalysisStorage::Statistics
AffinePhaseAnalysisStorage::getStatistics() const
{ return {internRequests, internHits, expressions.size()}; }

} // namespace mlir::quantum

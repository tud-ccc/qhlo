//===- AffineExpr.cpp - Symbolic GF(2) expressions
//--------------------------===//

#include "quantum-mlir/Dialect/Quantum/Analysis/affine/AffineExpr.h"

#include <algorithm>
#include <cassert>
#include <limits>
#include <llvm/ADT/DenseSet.h>
#include <utility>

namespace mlir::quantum::gf2 {

static bool readBit(const Vector &vector, size_t index)
{
    auto bit = vector.getBit(index);
    assert(
        llvm::succeeded(bit) && "Index must belong to the coefficient vector");
    return *bit;
}

static void setBit(Vector &vector, size_t index)
{
    auto result = vector.setBit(index);
    assert(
        llvm::succeeded(result)
        && "Index must belong to the coefficient vector");
    (void)result;
}

static Vector resizeCoefficients(const Vector &coefficients, size_t size)
{
    Vector resized(size);
    for (size_t i = 0; i < std::min(size, coefficients.getSize()); ++i)
        if (readBit(coefficients, i)) setBit(resized, i);
    return resized;
}

static Vector canonicalizeCoefficients(Vector coefficients)
{
    size_t size = coefficients.getSize();
    while (size && !readBit(coefficients, size - 1)) --size;
    if (size == coefficients.getSize()) return coefficients;
    return resizeCoefficients(coefficients, size);
}

struct SymbolEnvironment::State {
    size_t numSymbols = 0;
};

SymbolEnvironment::SymbolEnvironment() : state(std::make_shared<State>()) {}

size_t SymbolEnvironment::getNumSymbols() const { return state->numSymbols; }

size_t SymbolEnvironment::addSymbol()
{
    assert(
        state->numSymbols < std::numeric_limits<size_t>::max()
        && "Symbol coordinate space exhausted");
    return state->numSymbols++;
}

bool SymbolEnvironment::operator==(const SymbolEnvironment &other) const
{ return state == other.state; }

llvm::hash_code hash_value(const SymbolEnvironment &environment)
{ return llvm::hash_value(environment.state.get()); }

AffineExpr::AffineExpr(
    const SymbolEnvironment &environment,
    Vector coefficients,
    bool constant)
        : environment(environment),
          coefficients(canonicalizeCoefficients(std::move(coefficients))),
          constant(constant)
{}

AffineExpr AffineExpr::zero(const SymbolEnvironment &environment)
{ return AffineExpr(environment, Vector(), false); }

AffineExpr AffineExpr::one(const SymbolEnvironment &environment)
{ return AffineExpr(environment, Vector(), true); }

llvm::FailureOr<AffineExpr>
AffineExpr::variable(const SymbolEnvironment &environment, size_t symbol)
{
    if (symbol >= environment.getNumSymbols()) return llvm::failure();
    Vector coefficients(symbol + 1);
    setBit(coefficients, symbol);
    return AffineExpr(environment, std::move(coefficients), false);
}

llvm::FailureOr<AffineExpr> AffineExpr::fromCoefficients(
    const SymbolEnvironment &environment,
    Vector coefficients,
    bool constant)
{
    if (coefficients.getSize() > environment.getNumSymbols())
        return llvm::failure();
    return AffineExpr(environment, std::move(coefficients), constant);
}

llvm::FailureOr<bool> AffineExpr::getCoefficient(size_t symbol) const
{
    if (symbol >= environment.getNumSymbols()) return llvm::failure();
    if (symbol >= coefficients.getSize()) return false;
    return readBit(coefficients, symbol);
}

llvm::FailureOr<AffineExpr> AffineExpr::xorWith(const AffineExpr &other) const
{
    if (!(environment == other.environment)) return llvm::failure();
    size_t size =
        std::max(coefficients.getSize(), other.coefficients.getSize());
    Vector sum = resizeCoefficients(coefficients, size);
    Vector rhs = resizeCoefficients(other.coefficients, size);
    auto result = sum.xorWith(rhs);
    assert(llvm::succeeded(result) && "Aligned coefficient widths must match");
    (void)result;
    return AffineExpr(environment, std::move(sum), constant != other.constant);
}

bool AffineExpr::operator==(const AffineExpr &other) const
{
    return environment == other.environment
           && coefficients == other.coefficients && constant == other.constant;
}

llvm::FailureOr<AffineExpr> AffineExpr::substitute(
    const SymbolEnvironment &target,
    llvm::ArrayRef<AffineExpr> replacements) const
{
    if (replacements.size() < coefficients.getSize()
        || replacements.size() > environment.getNumSymbols())
        return llvm::failure();
    for (const AffineExpr &replacement : replacements)
        if (!(replacement.environment == target)) return llvm::failure();

    AffineExpr result(target, Vector(), constant);
    for (size_t i = 0; i < coefficients.getSize(); ++i) {
        if (!readBit(coefficients, i)) continue;
        auto sum = result.xorWith(replacements[i]);
        assert(llvm::succeeded(sum) && "Replacement scopes were checked above");
        result = std::move(*sum);
    }
    return result;
}

llvm::FailureOr<AffineExpr> AffineExpr::translate(
    const SymbolEnvironment &target,
    llvm::ArrayRef<size_t> mapping) const
{
    if (mapping.size() < coefficients.getSize()
        || mapping.size() > environment.getNumSymbols())
        return llvm::failure();

    llvm::SmallDenseSet<size_t> seen;
    size_t width = 0;
    for (size_t symbol : mapping) {
        if (symbol >= target.getNumSymbols() || !seen.insert(symbol).second)
            return llvm::failure();
        width = std::max(width, symbol + 1);
    }

    Vector translated(width);
    for (size_t i = 0; i < coefficients.getSize(); ++i)
        if (readBit(coefficients, i)) setBit(translated, mapping[i]);
    return AffineExpr(target, std::move(translated), constant);
}

} // namespace mlir::quantum::gf2

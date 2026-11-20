//===- GF2AffineRelation.cpp - Affine relation domain
//-----------------------===//

#include "quantum-mlir/Dialect/Quantum/Analysis/affine/GF2AffineRelation.h"

#include <algorithm>
#include <cassert>
#include <llvm/ADT/DenseMap.h>
#include <llvm/ADT/DenseSet.h>
#include <llvm/ADT/STLExtras.h>
#include <utility>

namespace mlir::quantum::gf2 {

template<typename T>
static T checkedValue(llvm::FailureOr<T> value)
{
    assert(llvm::succeeded(value) && "Internal dimensions were validated");
    return std::move(*value);
}

static void checkedSuccess(llvm::LogicalResult result)
{
    assert(llvm::succeeded(result) && "Internal dimensions were validated");
    (void)result;
}

RelationSignature::RelationSignature(
    const SymbolEnvironment &environment,
    llvm::ArrayRef<size_t> inputSymbols,
    llvm::ArrayRef<size_t> outputSymbols)
        : environment(environment),
          numInputs(inputSymbols.size()),
          symbols(inputSymbols)
{ symbols.append(outputSymbols.begin(), outputSymbols.end()); }

llvm::FailureOr<RelationSignature> RelationSignature::create(
    const SymbolEnvironment &environment,
    llvm::ArrayRef<size_t> inputSymbols,
    llvm::ArrayRef<size_t> outputSymbols)
{
    llvm::SmallDenseSet<size_t> seen;
    for (auto group : {inputSymbols, outputSymbols})
        for (size_t symbol : group)
            if (symbol >= environment.getNumSymbols()
                || !seen.insert(symbol).second)
                return llvm::failure();
    return RelationSignature(environment, inputSymbols, outputSymbols);
}

bool RelationSignature::operator==(const RelationSignature &other) const
{
    return environment == other.environment && numInputs == other.numInputs
           && symbols == other.symbols;
}

GF2AffineRelation::GF2AffineRelation(
    const RelationSignature &signature,
    Matrix constraints,
    bool unreachable)
        : signature(signature),
          constraints(std::move(constraints)),
          unreachable(unreachable)
{}

GF2AffineRelation GF2AffineRelation::top(const RelationSignature &signature)
{
    return GF2AffineRelation(
        signature,
        Matrix(0, signature.getNumCoordinates() + 1),
        false);
}

GF2AffineRelation GF2AffineRelation::bottom(const RelationSignature &signature)
{
    Matrix contradiction(1, signature.getNumCoordinates() + 1);
    checkedSuccess(contradiction.setBit(0, signature.getNumCoordinates()));
    return GF2AffineRelation(signature, std::move(contradiction), true);
}

GF2AffineRelation GF2AffineRelation::canonicalize(
    const RelationSignature &signature,
    Matrix equations)
{
    auto pivots = equations.rref();
    // A pivot in the constant column witnesses an inconsistent equation.
    if (!pivots.empty() && pivots.back() == signature.getNumCoordinates())
        return bottom(signature);

    Matrix canonical(pivots.size(), equations.getNumColumns());
    for (size_t row = 0; row < pivots.size(); ++row)
        checkedSuccess(
            canonical.setRow(row, checkedValue(equations.getRow(row))));
    return GF2AffineRelation(signature, std::move(canonical), false);
}

llvm::FailureOr<GF2AffineRelation> GF2AffineRelation::fromEquations(
    const RelationSignature &signature,
    llvm::ArrayRef<AffineExpr> equations)
{
    llvm::SmallDenseMap<size_t, size_t> columns;
    for (auto [column, symbol] : llvm::enumerate(signature.getSymbols()))
        columns.try_emplace(symbol, column);

    Matrix constraints(equations.size(), signature.getNumCoordinates() + 1);
    for (auto [row, equation] : llvm::enumerate(equations)) {
        if (!(equation.getEnvironment() == signature.getEnvironment()))
            return llvm::failure();
        const Vector &coefficients = equation.getCoefficients();
        for (size_t symbol = 0; symbol < coefficients.getSize(); ++symbol) {
            if (!checkedValue(coefficients.getBit(symbol))) continue;
            auto column = columns.find(symbol);
            if (column == columns.end()) return llvm::failure();
            checkedSuccess(constraints.setBit(row, column->second));
        }
        checkedSuccess(constraints.setBit(
            row,
            signature.getNumCoordinates(),
            equation.getConstant()));
    }
    return canonicalize(signature, std::move(constraints));
}

llvm::FailureOr<GF2AffineRelation>
GF2AffineRelation::identity(const RelationSignature &signature)
{
    if (signature.getNumInputs() != signature.getNumOutputs())
        return llvm::failure();
    Matrix constraints(
        signature.getNumInputs(),
        signature.getNumCoordinates() + 1);
    for (size_t i = 0; i < signature.getNumInputs(); ++i) {
        checkedSuccess(constraints.setBit(i, i));
        checkedSuccess(constraints.setBit(i, signature.getNumInputs() + i));
    }
    return canonicalize(signature, std::move(constraints));
}

llvm::SmallVector<AffineExpr> GF2AffineRelation::getConstraints() const
{
    llvm::SmallVector<AffineExpr> equations;
    if (unreachable) {
        equations.push_back(AffineExpr::one(signature.getEnvironment()));
        return equations;
    }
    size_t width = 0;
    for (size_t symbol : signature.getSymbols())
        width = std::max(width, symbol + 1);
    for (size_t row = 0; row < constraints.getNumRows(); ++row) {
        Vector coefficients(width);
        for (auto [column, symbol] : llvm::enumerate(signature.getSymbols()))
            if (checkedValue(constraints.getBit(row, column)))
                checkedSuccess(coefficients.setBit(symbol));
        equations.push_back(checkedValue(
            AffineExpr::fromCoefficients(
                signature.getEnvironment(),
                std::move(coefficients),
                checkedValue(
                    constraints.getBit(row, signature.getNumCoordinates())))));
    }
    return equations;
}

llvm::FailureOr<bool> GF2AffineRelation::contains(
    llvm::ArrayRef<bool> inputs,
    llvm::ArrayRef<bool> outputs) const
{
    if (inputs.size() != signature.getNumInputs()
        || outputs.size() != signature.getNumOutputs())
        return llvm::failure();
    if (unreachable) return false;

    for (size_t row = 0; row < constraints.getNumRows(); ++row) {
        bool value = checkedValue(
            constraints.getBit(row, signature.getNumCoordinates()));
        for (size_t column = 0; column < signature.getNumCoordinates();
             ++column) {
            bool bit = column < inputs.size() ? inputs[column]
                                              : outputs[column - inputs.size()];
            value ^= checkedValue(constraints.getBit(row, column)) && bit;
        }
        if (value) return false;
    }
    return true;
}

llvm::FailureOr<GF2AffineRelation>
GF2AffineRelation::intersect(const GF2AffineRelation &other) const
{
    if (!(signature == other.signature)) return llvm::failure();
    if (unreachable || other.unreachable) return bottom(signature);

    Matrix equations(
        constraints.getNumRows() + other.constraints.getNumRows(),
        signature.getNumCoordinates() + 1);
    size_t nextRow = 0;
    for (const Matrix* matrix : {&constraints, &other.constraints})
        for (size_t row = 0; row < matrix->getNumRows(); ++row)
            checkedSuccess(
                equations.setRow(nextRow++, checkedValue(matrix->getRow(row))));
    return canonicalize(signature, std::move(equations));
}

llvm::FailureOr<GF2AffineRelation>
    GF2AffineRelation::restrict(llvm::ArrayRef<AffineExpr> equations) const
{
    auto restriction = fromEquations(signature, equations);
    if (llvm::failed(restriction)) return llvm::failure();
    return intersect(*restriction);
}

bool GF2AffineRelation::operator==(const GF2AffineRelation &other) const
{
    return signature == other.signature && unreachable == other.unreachable
           && constraints == other.constraints;
}

} // namespace mlir::quantum::gf2

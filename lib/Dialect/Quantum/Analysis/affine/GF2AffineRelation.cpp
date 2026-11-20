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

static Vector
selectCoordinates(const Vector &vector, llvm::ArrayRef<size_t> columns)
{
    Vector selected(columns.size());
    for (auto [index, column] : llvm::enumerate(columns))
        checkedSuccess(
            selected.setBit(index, checkedValue(vector.getBit(column))));
    return selected;
}

// Predicate coordinates use environment symbol IDs; algebra rows use formal
// signature slots followed by the constant. Validate before either encoding
// equations or answering a query, including in unreachable contexts.
static llvm::FailureOr<Vector>
encodePredicate(const RelationSignature &signature, const AffineExpr &predicate)
{
    if (!(predicate.getEnvironment() == signature.getEnvironment()))
        return llvm::failure();
    llvm::SmallDenseMap<size_t, size_t> columns;
    for (auto [column, symbol] : llvm::enumerate(signature.getSymbols()))
        columns.try_emplace(symbol, column);
    Vector encoded(signature.getNumCoordinates() + 1);
    const Vector &coefficients = predicate.getCoefficients();
    for (size_t symbol = 0; symbol < coefficients.getSize(); ++symbol) {
        if (!checkedValue(coefficients.getBit(symbol))) continue;
        auto column = columns.find(symbol);
        if (column == columns.end()) return llvm::failure();
        checkedSuccess(encoded.setBit(column->second));
    }
    checkedSuccess(
        encoded.setBit(signature.getNumCoordinates(), predicate.getConstant()));
    return encoded;
}

static AffineExpr
decodePredicate(const RelationSignature &signature, const Vector &encoded)
{
    size_t width = 0;
    for (size_t symbol : signature.getSymbols())
        width = std::max(width, symbol + 1);
    Vector coefficients(width);
    for (auto [column, symbol] : llvm::enumerate(signature.getSymbols()))
        if (checkedValue(encoded.getBit(column)))
            checkedSuccess(coefficients.setBit(symbol));
    return checkedValue(
        AffineExpr::fromCoefficients(
            signature.getEnvironment(),
            std::move(coefficients),
            checkedValue(encoded.getBit(signature.getNumCoordinates()))));
}

// Map formal slots, not coincident environment indices. Unlisted symbols
// cannot occur in relation predicates, so their substitutions are immaterial.
static GF2AffineRelation mapRelation(
    const GF2AffineRelation &relation,
    const RelationSignature &target,
    llvm::ArrayRef<size_t> symbols)
{
    const auto &source = relation.getSignature();
    assert(symbols.size() == source.getNumCoordinates());
    llvm::SmallVector<AffineExpr> replacements(
        source.getEnvironment().getNumSymbols(),
        AffineExpr::zero(target.getEnvironment()));
    for (auto [slot, symbol] : llvm::enumerate(source.getSymbols()))
        replacements[symbol] = checkedValue(
            AffineExpr::variable(target.getEnvironment(), symbols[slot]));
    llvm::SmallVector<AffineExpr> equations;
    for (const auto &equation : relation.getConstraints())
        equations.push_back(checkedValue(
            equation.substitute(target.getEnvironment(), replacements)));
    return checkedValue(GF2AffineRelation::fromEquations(target, equations));
}

static AffineOutputParameterization
parameterizeOutputs(const GF2AffineRelation &relation)
{
    assert(!relation.isBottom());
    const auto &signature = relation.getSignature();
    // Put outputs first so RREF solves them in terms of the original caller
    // coordinates and free output choices, instead of changing caller basis.
    auto outputFirstSignature = checkedValue(
        RelationSignature::create(
            signature.getEnvironment(),
            signature.getOutputSymbols(),
            signature.getInputSymbols()));
    auto outputFirst = checkedValue(
        GF2AffineRelation::fromEquations(
            outputFirstSignature,
            relation.getConstraints()));
    llvm::SmallVector<std::optional<AffineExpr>> definitions(
        signature.getNumOutputs());
    for (const auto &equation : outputFirst.getConstraints())
        for (auto [slot, symbol] :
             llvm::enumerate(signature.getOutputSymbols())) {
            if (!checkedValue(equation.getCoefficient(symbol))) continue;
            definitions[slot] = equation;
            break;
        }

    AffineOutputParameterization result;
    llvm::SmallVector<AffineExpr> replacements(
        signature.getEnvironment().getNumSymbols(),
        AffineExpr::zero(result.environment));
    for (size_t symbol : signature.getInputSymbols()) {
        size_t mapped = result.environment.addSymbol();
        result.callerSymbols.push_back(mapped);
        replacements[symbol] =
            checkedValue(AffineExpr::variable(result.environment, mapped));
    }
    result.outputs.assign(
        signature.getNumOutputs(),
        AffineExpr::zero(result.environment));
    for (auto [slot, symbol] : llvm::enumerate(signature.getOutputSymbols())) {
        if (definitions[slot]) continue;
        size_t local = result.environment.addSymbol();
        result.localSymbols.push_back(local);
        result.outputs[slot] =
            checkedValue(AffineExpr::variable(result.environment, local));
        replacements[symbol] = result.outputs[slot];
    }
    // Every other pivot output has coefficient zero in an RREF row. Replacing
    // the row's own pivot by zero therefore leaves precisely its solved RHS.
    for (size_t slot = 0; slot < definitions.size(); ++slot)
        if (definitions[slot])
            result.outputs[slot] = checkedValue(
                definitions[slot]->substitute(
                    result.environment,
                    replacements));
    return result;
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

AffineGeneratorForm::AffineGeneratorForm(
    const RelationSignature &signature,
    std::optional<Vector> basePoint,
    llvm::ArrayRef<Vector> directions)
        : signature(signature),
          basePoint(std::move(basePoint)),
          directions(directions)
{}

AffineGeneratorForm
AffineGeneratorForm::bottom(const RelationSignature &signature)
{ return AffineGeneratorForm(signature, std::nullopt, {}); }

llvm::FailureOr<AffineGeneratorForm> AffineGeneratorForm::create(
    const RelationSignature &signature,
    Vector basePoint,
    llvm::ArrayRef<Vector> directions)
{
    if (basePoint.getSize() != signature.getNumCoordinates())
        return llvm::failure();
    for (const Vector &direction : directions)
        if (direction.getSize() != signature.getNumCoordinates())
            return llvm::failure();
    return AffineGeneratorForm(signature, std::move(basePoint), directions);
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
    Matrix constraints(equations.size(), signature.getNumCoordinates() + 1);
    for (auto [row, equation] : llvm::enumerate(equations)) {
        auto encoded = encodePredicate(signature, equation);
        if (llvm::failed(encoded)) return llvm::failure();
        checkedSuccess(constraints.setRow(row, *encoded));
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

GF2AffineRelation
GF2AffineRelation::fromGenerators(const AffineGeneratorForm &form)
{
    const RelationSignature &signature = form.getSignature();
    if (form.isBottom()) return bottom(signature);

    size_t width = signature.getNumCoordinates();
    // The normals annihilate all generator columns. Their affine offsets are
    // determined by b, so they describe exactly b plus the column span of G.
    Matrix directions =
        checkedValue(Matrix::fromRows(form.getDirections(), width));
    auto normals = directions.nullspace();
    Matrix equations(normals.size(), width + 1);
    for (auto [row, normal] : llvm::enumerate(normals)) {
        bool constant = false;
        for (size_t column = 0; column < width; ++column) {
            bool bit = checkedValue(normal.getBit(column));
            checkedSuccess(equations.setBit(row, column, bit));
            constant ^=
                bit && checkedValue(form.getBasePoint()->getBit(column));
        }
        checkedSuccess(equations.setBit(row, width, constant));
    }
    return canonicalize(signature, std::move(equations));
}

AffineGeneratorForm GF2AffineRelation::toGenerators() const
{
    if (unreachable) return AffineGeneratorForm::bottom(signature);

    size_t width = signature.getNumCoordinates();
    Matrix coefficients(constraints.getNumRows(), width);
    Vector basePoint(width);
    for (size_t row = 0; row < constraints.getNumRows(); ++row) {
        bool foundPivot = false;
        for (size_t column = 0; column < width; ++column) {
            bool bit = checkedValue(constraints.getBit(row, column));
            checkedSuccess(coefficients.setBit(row, column, bit));
            if (bit && !foundPivot) {
                // With free coordinates set to zero, each pivot equals its
                // row's constant in the canonical affine system.
                checkedSuccess(basePoint.setBit(
                    column,
                    checkedValue(constraints.getBit(row, width))));
                foundPivot = true;
            }
        }
    }
    return checkedValue(
        AffineGeneratorForm::create(
            signature,
            std::move(basePoint),
            coefficients.nullspace()));
}

llvm::SmallVector<AffineExpr> GF2AffineRelation::getConstraints() const
{
    llvm::SmallVector<AffineExpr> equations;
    if (unreachable) {
        equations.push_back(AffineExpr::one(signature.getEnvironment()));
        return equations;
    }
    for (size_t row = 0; row < constraints.getNumRows(); ++row)
        equations.push_back(
            decodePredicate(signature, checkedValue(constraints.getRow(row))));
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
GF2AffineRelation::join(const GF2AffineRelation &other) const
{
    if (!(signature == other.signature)) return llvm::failure();
    if (unreachable) return other;
    if (other.unreachable || *this == other) return *this;
    if (isTop() || other.isTop()) return top(signature);

    auto left = toGenerators();
    auto right = other.toGenerators();
    llvm::SmallVector<Vector> directions(left.getDirections());
    directions.append(
        right.getDirections().begin(),
        right.getDirections().end());
    // Relative to the first base point, the second affine space contributes
    // its directions and the displacement between the two base points.
    Vector displacement = *right.getBasePoint();
    checkedSuccess(displacement.xorWith(*left.getBasePoint()));
    directions.push_back(std::move(displacement));
    return fromGenerators(checkedValue(
        AffineGeneratorForm::create(
            signature,
            *left.getBasePoint(),
            directions)));
}

llvm::FailureOr<GF2AffineRelation> GF2AffineRelation::project(
    llvm::ArrayRef<size_t> inputSlots,
    llvm::ArrayRef<size_t> outputSlots) const
{
    llvm::SmallVector<size_t> inputs;
    llvm::SmallVector<size_t> outputs;
    llvm::SmallVector<size_t> columns;
    for (size_t slot : inputSlots) {
        if (slot >= signature.getNumInputs()) return llvm::failure();
        inputs.push_back(signature.getInputSymbols()[slot]);
        columns.push_back(slot);
    }
    for (size_t slot : outputSlots) {
        if (slot >= signature.getNumOutputs()) return llvm::failure();
        outputs.push_back(signature.getOutputSymbols()[slot]);
        columns.push_back(signature.getNumInputs() + slot);
    }
    auto projectedSignature =
        RelationSignature::create(signature.getEnvironment(), inputs, outputs);
    if (llvm::failed(projectedSignature)) return llvm::failure();
    if (unreachable) return bottom(*projectedSignature);

    // Project the joint generator vectors once, so their shared parameters
    // preserve correlations between every retained coordinate.
    auto form = toGenerators();
    Vector basePoint = selectCoordinates(*form.getBasePoint(), columns);
    llvm::SmallVector<Vector> directions;
    for (const Vector &direction : form.getDirections())
        directions.push_back(selectCoordinates(direction, columns));
    return fromGenerators(checkedValue(
        AffineGeneratorForm::create(
            *projectedSignature,
            std::move(basePoint),
            directions)));
}

llvm::FailureOr<GF2AffineRelation> GF2AffineRelation::compose(
    const GF2AffineRelation &next,
    const RelationSignature &resultSignature) const
{
    size_t numInputs = signature.getNumInputs();
    size_t numIntermediate = signature.getNumOutputs();
    size_t numOutputs = next.signature.getNumOutputs();
    if (numIntermediate != next.signature.getNumInputs()
        || resultSignature.getNumInputs() != numInputs
        || resultSignature.getNumOutputs() != numOutputs)
        return llvm::failure();
    if (unreachable || next.unreachable) return bottom(resultSignature);

    // Each application owns a distinct X,U,Y scope. In particular, using the
    // same relation twice does not identify its original inputs and outputs
    // across occurrences except at the intentional shared U boundary.
    SymbolEnvironment environment;
    llvm::SmallVector<size_t> inputs;
    llvm::SmallVector<size_t> outputs;
    llvm::SmallVector<size_t> leftSymbols;
    llvm::SmallVector<size_t> rightSymbols;
    llvm::SmallVector<size_t> inputSlots;
    llvm::SmallVector<size_t> outputSlots;
    for (size_t i = 0; i < numInputs; ++i) {
        inputs.push_back(environment.addSymbol());
        leftSymbols.push_back(inputs.back());
        inputSlots.push_back(i);
    }
    for (size_t i = 0; i < numIntermediate; ++i) {
        outputs.push_back(environment.addSymbol());
        leftSymbols.push_back(outputs.back());
        rightSymbols.push_back(outputs.back());
    }
    for (size_t i = 0; i < numOutputs; ++i) {
        outputs.push_back(environment.addSymbol());
        rightSymbols.push_back(outputs.back());
        outputSlots.push_back(numIntermediate + i);
    }
    auto jointSignature =
        checkedValue(RelationSignature::create(environment, inputs, outputs));
    auto left = mapRelation(*this, jointSignature, leftSymbols);
    auto right = mapRelation(next, jointSignature, rightSymbols);
    auto joint = checkedValue(left.intersect(right));
    auto projected = checkedValue(joint.project(inputSlots, outputSlots));
    return mapRelation(
        projected,
        resultSignature,
        resultSignature.getSymbols());
}

llvm::FailureOr<AffineRelationApplication> GF2AffineRelation::apply(
    llvm::ArrayRef<AffineExpr> incoming,
    const GF2AffineRelation &callerContext,
    const RelationSignature &resultSignature) const
{
    const auto &callerSignature = callerContext.getSignature();
    if (incoming.size() != signature.getNumInputs()
        || resultSignature.getNumInputs() != callerSignature.getNumCoordinates()
        || resultSignature.getNumOutputs() != signature.getNumOutputs())
        return llvm::failure();
    for (const auto &expression : incoming)
        if (llvm::failed(encodePredicate(callerSignature, expression)))
            return llvm::failure();

    // The graph C -> incoming(C) preserves all caller/history coordinates,
    // including those not used by the incoming tuple. Compose it with R once.
    SymbolEnvironment environment;
    llvm::SmallVector<size_t> callerSymbols;
    llvm::SmallVector<size_t> inputSymbols;
    llvm::SmallVector<AffineExpr> replacements(
        callerSignature.getEnvironment().getNumSymbols(),
        AffineExpr::zero(environment));
    for (size_t symbol : callerSignature.getSymbols()) {
        size_t mapped = environment.addSymbol();
        callerSymbols.push_back(mapped);
        replacements[symbol] =
            checkedValue(AffineExpr::variable(environment, mapped));
    }
    for (size_t i = 0; i < incoming.size(); ++i)
        inputSymbols.push_back(environment.addSymbol());
    auto graphSignature = checkedValue(
        RelationSignature::create(environment, callerSymbols, inputSymbols));
    auto graph = mapRelation(callerContext, graphSignature, callerSymbols);
    llvm::SmallVector<AffineExpr> equations;
    for (auto [slot, expression] : llvm::enumerate(incoming)) {
        auto substituted =
            checkedValue(expression.substitute(environment, replacements));
        equations.push_back(checkedValue(substituted.xorWith(checkedValue(
            AffineExpr::variable(environment, inputSymbols[slot])))));
    }
    graph = checkedValue(graph.restrict(equations));
    auto relation = checkedValue(graph.compose(*this, resultSignature));
    std::optional<AffineOutputParameterization> parameterization;
    if (!relation.isBottom()) parameterization = parameterizeOutputs(relation);
    return AffineRelationApplication{
        std::move(relation),
        std::move(parameterization)};
}

llvm::FailureOr<GF2AffineRelation>
    GF2AffineRelation::restrict(llvm::ArrayRef<AffineExpr> equations) const
{
    auto restriction = fromEquations(signature, equations);
    if (llvm::failed(restriction)) return llvm::failure();
    return intersect(*restriction);
}

llvm::FailureOr<std::optional<AffineExpr>>
GF2AffineRelation::normalize(const AffineExpr &predicate) const
{
    auto encoded = encodePredicate(signature, predicate);
    if (llvm::failed(encoded)) return llvm::failure();
    if (unreachable) return std::optional<AffineExpr>();

    // RREF rows have distinct leading coordinates and zeros at every other
    // pivot. Eliminating those coordinates gives the unique coset remainder
    // modulo the affine equations, including their constant bits.
    for (size_t row = 0; row < constraints.getNumRows(); ++row)
        for (size_t column = 0; column < signature.getNumCoordinates();
             ++column) {
            if (!checkedValue(constraints.getBit(row, column))) continue;
            if (checkedValue(encoded->getBit(column)))
                checkedSuccess(
                    encoded->xorWith(checkedValue(constraints.getRow(row))));
            break;
        }
    return std::optional<AffineExpr>(decodePredicate(signature, *encoded));
}

llvm::FailureOr<PredicateProof>
GF2AffineRelation::proveZero(const AffineExpr &predicate) const
{
    auto normalized = normalize(predicate);
    if (llvm::failed(normalized)) return llvm::failure();
    if (!normalized->has_value()) return PredicateProof::Unreachable;
    return **normalized == AffineExpr::zero(signature.getEnvironment())
               ? PredicateProof::Proven
               : PredicateProof::NotProven;
}

llvm::FailureOr<PredicateProof> GF2AffineRelation::proveEqual(
    const AffineExpr &left,
    const AffineExpr &right) const
{
    // Validate both predicates independently: invalid coordinates must not
    // disappear through XOR cancellation, even when the context is bottom.
    auto normalizedLeft = normalize(left);
    if (llvm::failed(normalizedLeft)) return llvm::failure();
    auto normalizedRight = normalize(right);
    if (llvm::failed(normalizedRight)) return llvm::failure();
    if (!normalizedLeft->has_value()) return PredicateProof::Unreachable;
    return **normalizedLeft == **normalizedRight ? PredicateProof::Proven
                                                 : PredicateProof::NotProven;
}

bool GF2AffineRelation::operator==(const GF2AffineRelation &other) const
{
    return signature == other.signature && unreachable == other.unreachable
           && constraints == other.constraints;
}

} // namespace mlir::quantum::gf2

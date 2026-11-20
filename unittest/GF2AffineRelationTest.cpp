//===- GF2AffineRelationTest.cpp - Affine relation tests
//--------------------===//

#include "quantum-mlir/Dialect/Quantum/Analysis/affine/GF2AffineRelation.h"

#include "GF2TestOracle.h"

#include <algorithm>
#include <cstdint>
#include <doctest/doctest.h>
#include <llvm/ADT/SmallVector.h>
#include <map>
#include <set>
#include <utility>
#include <vector>

namespace {

using mlir::quantum::gf2::AffineExpr;
using mlir::quantum::gf2::AffineGeneratorForm;
using mlir::quantum::gf2::AffineRelationApplication;
using mlir::quantum::gf2::GF2AffineRelation;
using mlir::quantum::gf2::PredicateProof;
using mlir::quantum::gf2::RelationSignature;
using mlir::quantum::gf2::SymbolEnvironment;
using mlir::quantum::gf2::Vector;

template<typename T>
T takeValue(llvm::FailureOr<T> result)
{
    REQUIRE(llvm::succeeded(result));
    return std::move(*result);
}

SymbolEnvironment makeEnvironment(size_t size)
{
    SymbolEnvironment environment;
    for (size_t i = 0; i < size; ++i) CHECK(environment.addSymbol() == i);
    return environment;
}

RelationSignature makeSignature(size_t numInputs, size_t numOutputs)
{
    SymbolEnvironment environment;
    llvm::SmallVector<size_t> inputs;
    llvm::SmallVector<size_t> outputs;
    for (size_t i = 0; i < numInputs; ++i)
        inputs.push_back(environment.addSymbol());
    for (size_t i = 0; i < numOutputs; ++i)
        outputs.push_back(environment.addSymbol());
    return takeValue(RelationSignature::create(environment, inputs, outputs));
}

// Masks use formal slot order, followed by the constant, not environment order.
AffineExpr equation(const RelationSignature &signature, unsigned mask)
{
    REQUIRE(signature.getNumCoordinates() <= gf2_test::maxCoordinates);
    Vector coefficients(signature.getEnvironment().getNumSymbols());
    for (size_t i = 0; i < signature.getNumCoordinates(); ++i)
        REQUIRE(
            llvm::succeeded(coefficients.setBit(
                signature.getSymbols()[i],
                (mask >> i) & 1)));
    return takeValue(
        AffineExpr::fromCoefficients(
            signature.getEnvironment(),
            std::move(coefficients),
            (mask >> signature.getNumCoordinates()) & 1));
}

GF2AffineRelation
fromMasks(const RelationSignature &signature, llvm::ArrayRef<unsigned> masks)
{
    llvm::SmallVector<AffineExpr> equations;
    for (unsigned mask : masks) equations.push_back(equation(signature, mask));
    return takeValue(GF2AffineRelation::fromEquations(signature, equations));
}

bool containsMask(const GF2AffineRelation &relation, unsigned assignment)
{
    const RelationSignature &signature = relation.getSignature();
    REQUIRE(signature.getNumCoordinates() <= gf2_test::maxCoordinates);
    llvm::SmallVector<bool> inputs;
    llvm::SmallVector<bool> outputs;
    for (size_t i = 0; i < signature.getNumInputs(); ++i)
        inputs.push_back((assignment >> i) & 1);
    for (size_t i = 0; i < signature.getNumOutputs(); ++i)
        outputs.push_back((assignment >> (signature.getNumInputs() + i)) & 1);
    return takeValue(relation.contains(inputs, outputs));
}

// Shared scalar oracle, independent of production elimination and conversion.
using gf2_test::satisfies;

Vector vectorFromMask(size_t width, unsigned mask)
{
    REQUIRE(width <= gf2_test::maxCoordinates);
    Vector vector(width);
    for (size_t i = 0; i < width; ++i)
        REQUIRE(llvm::succeeded(vector.setBit(i, (mask >> i) & 1)));
    return vector;
}

unsigned vectorMask(const Vector &vector)
{
    REQUIRE(vector.getSize() <= gf2_test::maxCoordinates);
    unsigned mask = 0;
    for (size_t i = 0; i < vector.getSize(); ++i)
        if (takeValue(vector.getBit(i))) mask |= 1u << i;
    return mask;
}

// Enumerate b XOR Gη directly, without production conversion, elimination,
// or relation membership. All coordinates share each parameter assignment.
std::set<unsigned> generatedPoints(const AffineGeneratorForm &form)
{
    std::set<unsigned> points;
    if (form.isBottom()) {
        CHECK(form.getBasePoint() == nullptr);
        return points;
    }
    REQUIRE(form.getBasePoint() != nullptr);
    llvm::SmallVector<unsigned> directions;
    for (const auto &direction : form.getDirections())
        directions.push_back(vectorMask(direction));
    return gf2_test::parameterize(
        form.getSignature().getNumCoordinates(),
        vectorMask(*form.getBasePoint()),
        directions);
}

struct SmallRelation {
    GF2AffineRelation relation;
    std::set<unsigned> points;
};

std::vector<SmallRelation> smallRelations(const RelationSignature &signature)
{
    size_t coordinates = signature.getNumCoordinates();
    REQUIRE(coordinates <= 3);
    std::map<std::set<unsigned>, GF2AffineRelation> unique;
    unsigned rowMask = (1u << (coordinates + 1)) - 1;
    // Every affine space in at most three coordinates has a representation
    // among these systems. Keys come solely from scalar equation evaluation.
    for (size_t rows = 0; rows <= 3; ++rows) {
        for (unsigned encoding = 0;
             encoding < (1u << ((coordinates + 1) * rows));
             ++encoding) {
            llvm::SmallVector<unsigned> masks;
            for (size_t row = 0; row < rows; ++row)
                masks.push_back(
                    (encoding >> ((coordinates + 1) * row)) & rowMask);
            auto points = gf2_test::solutions(masks, coordinates);
            if (!unique.contains(points))
                unique.emplace(points, fromMasks(signature, masks));
        }
    }
    std::vector<SmallRelation> result;
    for (const auto &[points, relation] : unique)
        result.push_back({relation, points});
    return result;
}

using gf2_test::hull;

std::vector<llvm::SmallVector<size_t>> retainedOrders(size_t count)
{
    std::vector<llvm::SmallVector<size_t>> orders;
    auto visit = [&](auto &&self, llvm::SmallVector<size_t> prefix) -> void {
        orders.push_back(prefix);
        for (size_t slot = 0; slot < count; ++slot) {
            if (std::find(prefix.begin(), prefix.end(), slot) != prefix.end())
                continue;
            auto next = prefix;
            next.push_back(slot);
            self(self, std::move(next));
        }
    };
    visit(visit, {});
    return orders;
}

// Evaluate expression bits directly; no relation queries or algebra are used.
bool evaluateExpression(const AffineExpr &expression, unsigned assignment)
{
    REQUIRE(expression.getEnvironment().getNumSymbols() <= 8);
    bool value = expression.getConstant();
    for (size_t bit = 0; bit < expression.getCoefficients().getSize(); ++bit)
        value ^= takeValue(expression.getCoefficients().getBit(bit))
                 && ((assignment >> bit) & 1);
    return value;
}

// Check both the joint relation and the conditional output parameterization.
// Admitted callers come from the independent expected points, not from a
// production projection that could hide a missing input restriction.
void checkApplication(
    const AffineRelationApplication &application,
    const std::set<unsigned> &expected)
{
    const auto &signature = application.relation.getSignature();
    size_t callerCoordinates = signature.getNumInputs();
    REQUIRE(signature.getNumCoordinates() <= gf2_test::maxCoordinates);
    for (unsigned point = 0; point < (1u << signature.getNumCoordinates());
         ++point)
        CHECK(
            containsMask(application.relation, point)
            == expected.contains(point));
    CHECK(application.parameterization.has_value() == !expected.empty());
    llvm::SmallVector<size_t> callerSlots;
    for (size_t i = 0; i < callerCoordinates; ++i) callerSlots.push_back(i);
    auto callerConstraints =
        takeValue(application.relation.project(callerSlots, {}));
    std::set<unsigned> admitted;
    for (unsigned point : expected)
        admitted.insert(point & ((1u << callerCoordinates) - 1));
    for (unsigned caller = 0; caller < (1u << callerCoordinates); ++caller)
        CHECK(
            containsMask(callerConstraints, caller)
            == admitted.contains(caller));
    if (!application.parameterization) return;
    const auto &parameterization = *application.parameterization;
    REQUIRE(parameterization.callerSymbols.size() == callerCoordinates);
    REQUIRE(parameterization.outputs.size() == signature.getNumOutputs());
    gf2_test::checkBudget(
        {callerCoordinates,
         signature.getNumOutputs(),
         parameterization.localSymbols.size()});
    std::set<size_t> symbols(
        parameterization.callerSymbols.begin(),
        parameterization.callerSymbols.end());
    symbols.insert(
        parameterization.localSymbols.begin(),
        parameterization.localSymbols.end());
    CHECK(
        symbols.size()
        == callerCoordinates + parameterization.localSymbols.size());
    CHECK(symbols.size() == parameterization.environment.getNumSymbols());
    std::set<unsigned> generated;
    for (unsigned caller : admitted)
        for (unsigned locals = 0;
             locals < (1u << parameterization.localSymbols.size());
             ++locals) {
            unsigned assignment = 0;
            for (size_t i = 0; i < callerCoordinates; ++i)
                assignment |= ((caller >> i) & 1)
                              << parameterization.callerSymbols[i];
            for (size_t i = 0; i < parameterization.localSymbols.size(); ++i)
                assignment |= ((locals >> i) & 1)
                              << parameterization.localSymbols[i];
            unsigned point = caller;
            for (size_t i = 0; i < parameterization.outputs.size(); ++i) {
                CHECK(
                    parameterization.outputs[i].getEnvironment()
                    == parameterization.environment);
                point |= unsigned(evaluateExpression(
                             parameterization.outputs[i],
                             assignment))
                         << (callerCoordinates + i);
            }
            generated.insert(point);
        }
    CHECK(generated == expected);
}

} // namespace

TEST_CASE("GF2 relations preserve explicit ordered interfaces")
{
    SymbolEnvironment environment = makeEnvironment(6);
    auto signature =
        takeValue(RelationSignature::create(environment, {2, 0}, {4}));
    CHECK(signature.getNumInputs() == 2);
    CHECK(signature.getNumOutputs() == 1);
    CHECK(signature.getNumCoordinates() == 3);
    CHECK(signature.getInputSymbols() == llvm::ArrayRef<size_t>({2, 0}));
    CHECK(signature.getOutputSymbols() == llvm::ArrayRef<size_t>({4}));

    GF2AffineRelation top = GF2AffineRelation::top(signature);
    GF2AffineRelation bottom = GF2AffineRelation::bottom(signature);
    CHECK(top.getSignature() == signature);
    CHECK(bottom.getSignature() == signature);
    GF2AffineRelation relation = fromMasks(signature, {0b1101});
    CHECK(takeValue(relation.contains({true, false}, {false})));
    CHECK_FALSE(takeValue(relation.contains({false, false}, {false})));
    CHECK(takeValue(relation.contains({false, true}, {true})));
    CHECK(
        takeValue(
            GF2AffineRelation::fromEquations(
                signature,
                relation.getConstraints()))
        == relation);

    CHECK(environment.addSymbol() == 6);
    CHECK(top.getSignature().getNumCoordinates() == 3);
    CHECK(bottom.getSignature() == signature);
    CHECK(fromMasks(signature, {0b1101}) == relation);
    AffineExpr unlisted = takeValue(AffineExpr::variable(environment, 6));
    CHECK(llvm::failed(relation.restrict({unlisted})));
}

TEST_CASE("GF2 relations distinguish top bottom and predicate constants")
{
    for (size_t inputs : {0u, 1u, 2u}) {
        for (size_t outputs : {0u, 1u}) {
            RelationSignature signature = makeSignature(inputs, outputs);
            GF2AffineRelation top = GF2AffineRelation::top(signature);
            GF2AffineRelation bottom = GF2AffineRelation::bottom(signature);
            CHECK(top.isTop());
            CHECK_FALSE(top.isBottom());
            CHECK(bottom.isBottom());
            CHECK_FALSE(bottom.isTop());
            CHECK_FALSE(top == bottom);
            CHECK(top.getNumConstraints() == 0);
            CHECK(bottom.getNumConstraints() == 1);
            CHECK(top.getConstraints().empty());
            auto contradiction = bottom.getConstraints();
            REQUIRE(contradiction.size() == 1);
            CHECK(
                contradiction[0]
                == AffineExpr::one(signature.getEnvironment()));
            CHECK(
                takeValue(GF2AffineRelation::fromEquations(signature, {}))
                == top);
            CHECK(
                takeValue(
                    GF2AffineRelation::fromEquations(
                        signature,
                        {AffineExpr::zero(signature.getEnvironment())}))
                == top);
            CHECK(
                takeValue(
                    GF2AffineRelation::fromEquations(signature, contradiction))
                == bottom);
            for (unsigned assignment = 0;
                 assignment < (1u << signature.getNumCoordinates());
                 ++assignment) {
                CHECK(containsMask(top, assignment));
                CHECK_FALSE(containsMask(bottom, assignment));
            }
        }
    }
    RelationSignature empty = makeSignature(0, 0);
    CHECK(
        takeValue(GF2AffineRelation::identity(empty))
        == GF2AffineRelation::top(empty));
}

TEST_CASE("GF2 relation constraints are canonical across redundant equations")
{
    RelationSignature signature = makeSignature(2, 1);
    GF2AffineRelation first = fromMasks(signature, {0b0011, 0b1110});
    GF2AffineRelation redundant =
        fromMasks(signature, {0, 0b1110, 0b1101, 0b0011, 0b0011});
    CHECK(first == redundant);
    CHECK(first.getNumConstraints() == 2);
    CHECK(first.getConstraints() == redundant.getConstraints());
    CHECK(
        takeValue(
            GF2AffineRelation::fromEquations(signature, first.getConstraints()))
        == first);
    CHECK(fromMasks(signature, {0b0011, 0b1011}).isBottom());
    CHECK(fromMasks(signature, {0b1000}).isBottom());
    CHECK_FALSE(first.isTop());
    CHECK_FALSE(first.isBottom());
}

TEST_CASE("GF2 relation identity pairs input and output slots")
{
    SymbolEnvironment environment = makeEnvironment(4);
    auto signature =
        takeValue(RelationSignature::create(environment, {3, 1}, {0, 2}));
    GF2AffineRelation identity =
        takeValue(GF2AffineRelation::identity(signature));
    CHECK(identity.getNumConstraints() == 2);
    for (unsigned input = 0; input < 4; ++input)
        for (unsigned output = 0; output < 4; ++output)
            CHECK(
                containsMask(identity, input | (output << 2))
                == (input == output));
    CHECK(llvm::failed(GF2AffineRelation::identity(makeSignature(1, 2))));

    RelationSignature wideSignature = makeSignature(65, 65);
    GF2AffineRelation wide =
        takeValue(GF2AffineRelation::identity(wideSignature));
    llvm::SmallVector<bool> inputs(65, false);
    inputs[0] = true;
    inputs[64] = true;
    auto outputs = inputs;
    CHECK(takeValue(wide.contains(inputs, outputs)));
    outputs[64] = false;
    CHECK_FALSE(takeValue(wide.contains(inputs, outputs)));
    CHECK(
        takeValue(
            GF2AffineRelation::fromEquations(
                wideSignature,
                wide.getConstraints()))
        == wide);
}

TEST_CASE("GF2 relation invalid dimensions and scopes fail explicitly")
{
    SymbolEnvironment environment = makeEnvironment(3);
    CHECK(llvm::failed(RelationSignature::create(environment, {0, 0}, {1})));
    CHECK(llvm::failed(RelationSignature::create(environment, {0}, {0})));
    CHECK(llvm::failed(RelationSignature::create(environment, {}, {1, 1})));
    CHECK(llvm::failed(RelationSignature::create(environment, {3}, {})));
    auto signature =
        takeValue(RelationSignature::create(environment, {0}, {1}));
    auto reversed = takeValue(RelationSignature::create(environment, {1}, {0}));
    auto partition =
        takeValue(RelationSignature::create(environment, {0, 1}, {}));
    auto unrelated = makeSignature(1, 1);
    GF2AffineRelation top = GF2AffineRelation::top(signature);
    GF2AffineRelation bottom = GF2AffineRelation::bottom(signature);
    for (const auto &other : {reversed, partition, unrelated}) {
        CHECK_FALSE(top == GF2AffineRelation::top(other));
        CHECK(llvm::failed(top.intersect(GF2AffineRelation::top(other))));
        CHECK(llvm::failed(bottom.intersect(GF2AffineRelation::bottom(other))));
    }
    CHECK(llvm::failed(top.contains({}, {false})));
    CHECK(llvm::failed(top.contains({false}, {})));
    CHECK(llvm::failed(bottom.contains({false, false}, {false})));
    CHECK(
        llvm::failed(
            GF2AffineRelation::fromEquations(
                signature,
                {AffineExpr::zero(unrelated.getEnvironment())})));
    CHECK(
        llvm::failed(
            bottom.restrict({AffineExpr::one(unrelated.getEnvironment())})));
    auto unlisted = takeValue(AffineExpr::variable(environment, 2));
    CHECK(llvm::failed(top.restrict({unlisted})));
    CHECK(top.isTop());
    CHECK(bottom.isBottom());
}

TEST_CASE("GF2 relation restriction preserves joint caller correlations")
{
    RelationSignature signature = makeSignature(2, 1);
    GF2AffineRelation relation = fromMasks(signature, {0b0111});
    auto restricted =
        takeValue(relation.restrict({equation(signature, 0b1001)}));
    auto singleton =
        takeValue(restricted.restrict({equation(signature, 0b0010)}));
    CHECK(takeValue(singleton.contains({true, false}, {true})));
    CHECK_FALSE(takeValue(singleton.contains({true, false}, {false})));
    CHECK_FALSE(takeValue(singleton.contains({false, false}, {false})));
    CHECK(takeValue(singleton.restrict({equation(signature, 0b0001)}))
              .isBottom());
    CHECK(takeValue(relation.restrict({})) == relation);
    CHECK(relation == fromMasks(signature, {0b0111}));
    CHECK(
        restricted
        == takeValue(relation.intersect(fromMasks(signature, {0b1001}))));
}

TEST_CASE("GF2 relation intersection obeys lattice laws and point semantics")
{
    RelationSignature signature = makeSignature(1, 2);
    GF2AffineRelation top = GF2AffineRelation::top(signature);
    GF2AffineRelation bottom = GF2AffineRelation::bottom(signature);
    for (unsigned first = 0; first < 16; ++first) {
        GF2AffineRelation a = fromMasks(signature, {first});
        CHECK(takeValue(a.intersect(a)) == a);
        CHECK(takeValue(a.intersect(top)) == a);
        CHECK(takeValue(top.intersect(a)) == a);
        CHECK(takeValue(a.intersect(bottom)) == bottom);
        for (unsigned second = 0; second < 16; ++second) {
            GF2AffineRelation b = fromMasks(signature, {second});
            GF2AffineRelation ab = takeValue(a.intersect(b));
            CHECK(ab == takeValue(b.intersect(a)));
            for (unsigned point = 0; point < 8; ++point)
                CHECK(
                    containsMask(ab, point)
                    == satisfies({first, second}, 3, point));
            for (unsigned third = 0; third < 16; ++third) {
                GF2AffineRelation c = fromMasks(signature, {third});
                auto bc = takeValue(b.intersect(c));
                CHECK(takeValue(ab.intersect(c)) == takeValue(a.intersect(bc)));
            }
        }
    }
}

TEST_CASE("GF2 relation canonical equality matches enumerated solution sets")
{
    // Enumerate systems with at most three total coordinates and three rows.
    // The point-set key does not use RREF, production membership, or equality.
    for (size_t coordinates = 0; coordinates <= 3; ++coordinates) {
        RelationSignature signature =
            makeSignature(coordinates / 2, coordinates - coordinates / 2);
        std::map<unsigned, GF2AffineRelation> representatives;
        unsigned rowMask = (1u << (coordinates + 1)) - 1;
        for (size_t rowCount = 0; rowCount <= 3; ++rowCount) {
            for (unsigned encoded = 0;
                 encoded < (1u << ((coordinates + 1) * rowCount));
                 ++encoded) {
                CAPTURE(coordinates);
                CAPTURE(rowCount);
                CAPTURE(encoded);
                llvm::SmallVector<unsigned> masks;
                for (size_t row = 0; row < rowCount; ++row)
                    masks.push_back(
                        (encoded >> ((coordinates + 1) * row)) & rowMask);
                GF2AffineRelation relation = fromMasks(signature, masks);
                unsigned points = 0;
                for (unsigned point = 0; point < (1u << coordinates); ++point) {
                    bool member = satisfies(masks, coordinates, point);
                    CHECK(containsMask(relation, point) == member);
                    if (member) points |= 1u << point;
                }
                auto [entry, inserted] =
                    representatives.try_emplace(points, relation);
                CHECK(relation == entry->second);
                CHECK(relation.isBottom() == (points == 0));
                unsigned allPoints = (1u << (1u << coordinates)) - 1;
                CHECK(relation.isTop() == (points == allPoints));
                CHECK(
                    takeValue(
                        GF2AffineRelation::fromEquations(
                            signature,
                            relation.getConstraints()))
                    == relation);
                // Distinct point sets must never have equal canonical forms.
                if (inserted)
                    for (const auto &[otherPoints, other] : representatives)
                        CHECK((relation == other) == (points == otherPoints));
            }
        }
    }
}

TEST_CASE("GF2 generator forms distinguish bottom singleton and top")
{
    for (size_t coordinates = 0; coordinates <= 3; ++coordinates) {
        RelationSignature signature =
            makeSignature(coordinates / 2, coordinates - coordinates / 2);
        auto bottom = GF2AffineRelation::bottom(signature).toGenerators();
        CHECK(bottom.isBottom());
        CHECK(bottom.getSignature() == signature);
        CHECK(bottom.getNumParameters() == 0);
        CHECK(generatedPoints(bottom).empty());
        CHECK(GF2AffineRelation::fromGenerators(bottom).isBottom());

        auto singleton = takeValue(
            AffineGeneratorForm::create(signature, Vector(coordinates), {}));
        CHECK_FALSE(singleton.isBottom());
        CHECK(singleton.getNumParameters() == 0);
        CHECK(generatedPoints(singleton) == std::set<unsigned>{0});
        auto relation = GF2AffineRelation::fromGenerators(singleton);
        CHECK_FALSE(relation.isBottom());
        CHECK(relation.getNumConstraints() == coordinates);
        CHECK(
            generatedPoints(relation.toGenerators()) == std::set<unsigned>{0});

        auto top = GF2AffineRelation::top(signature).toGenerators();
        CHECK_FALSE(top.isBottom());
        CHECK(top.getNumParameters() == coordinates);
        CHECK(generatedPoints(top).size() == (1u << coordinates));
        CHECK(GF2AffineRelation::fromGenerators(top).isTop());
        if (coordinates == 0) CHECK(relation.isTop());
    }
}

TEST_CASE(
    "GF2 generators jointly preserve restricted inputs and correlated outputs")
{
    SymbolEnvironment environment = makeEnvironment(6);
    RelationSignature signature =
        takeValue(RelationSignature::create(environment, {4}, {2, 0}));
    auto form = takeValue(
        AffineGeneratorForm::create(
            signature,
            vectorFromMask(3, 0b001),
            {vectorFromMask(3, 0b110)}));
    GF2AffineRelation relation = GF2AffineRelation::fromGenerators(form);
    CHECK(relation == fromMasks(signature, {0b1001, 0b0110}));
    auto parameterized = relation.toGenerators();
    CHECK(parameterized.getSignature() == signature);
    CHECK(parameterized.getNumParameters() == 1);
    CHECK(generatedPoints(parameterized) == std::set<unsigned>{0b001, 0b111});
    CHECK(takeValue(relation.contains({true}, {false, false})));
    CHECK(takeValue(relation.contains({true}, {true, true})));
    CHECK_FALSE(takeValue(relation.contains({false}, {false, false})));
    CHECK_FALSE(takeValue(relation.contains({true}, {true, false})));

    auto offset = takeValue(
        AffineGeneratorForm::create(
            signature,
            vectorFromMask(3, 0b100),
            {vectorFromMask(3, 0b111)}));
    auto affine = GF2AffineRelation::fromGenerators(offset);
    CHECK(
        generatedPoints(affine.toGenerators())
        == std::set<unsigned>{0b100, 0b011});
    CHECK(affine == fromMasks(signature, {0b0011, 0b1101}));
    CHECK(environment.addSymbol() == 6);
    CHECK(parameterized.getSignature().getNumCoordinates() == 3);
    CHECK(GF2AffineRelation::fromGenerators(parameterized) == relation);
}

TEST_CASE("GF2 generator conversion ignores redundant and reordered directions")
{
    RelationSignature signature = makeSignature(2, 1);
    Vector base = vectorFromMask(3, 0b010);
    Vector a = vectorFromMask(3, 0b001);
    Vector b = vectorFromMask(3, 0b110);
    auto minimal =
        takeValue(AffineGeneratorForm::create(signature, base, {a, b}));
    auto redundant = takeValue(
        AffineGeneratorForm::create(
            signature,
            base,
            {b, a, vectorFromMask(3, 0b111), Vector(3), a}));
    auto relation = GF2AffineRelation::fromGenerators(minimal);
    CHECK(GF2AffineRelation::fromGenerators(redundant) == relation);
    CHECK(generatedPoints(minimal) == generatedPoints(redundant));
    CHECK(relation.toGenerators().getNumParameters() == 2);
    auto shifted = takeValue(
        AffineGeneratorForm::create(
            signature,
            vectorFromMask(3, 0b011),
            {a, b}));
    CHECK(GF2AffineRelation::fromGenerators(shifted) == relation);
    REQUIRE(llvm::succeeded(base.setBit(0)));
    REQUIRE(llvm::succeeded(a.setBit(1)));
    CHECK(GF2AffineRelation::fromGenerators(minimal) == relation);
}

TEST_CASE("GF2 generator forms validate dimensions against the fixed signature")
{
    RelationSignature signature = makeSignature(1, 1);
    CHECK(llvm::failed(AffineGeneratorForm::create(signature, Vector(1), {})));
    CHECK(llvm::failed(AffineGeneratorForm::create(signature, Vector(3), {})));
    CHECK(
        llvm::failed(
            AffineGeneratorForm::create(signature, Vector(2), {Vector(1)})));
    CHECK(
        llvm::failed(
            AffineGeneratorForm::create(signature, Vector(2), {Vector(3)})));
    auto bottom = AffineGeneratorForm::bottom(signature);
    CHECK(bottom.getSignature() == signature);
    CHECK(bottom.getBasePoint() == nullptr);
    CHECK(bottom.getDirections().empty());
    SymbolEnvironment alias = signature.getEnvironment();
    CHECK(alias.addSymbol() == 2);
    CHECK(llvm::failed(AffineGeneratorForm::create(signature, Vector(3), {})));
    CHECK(
        takeValue(AffineGeneratorForm::create(signature, Vector(2), {}))
            .getSignature()
        == signature);
}

TEST_CASE("GF2 generator conversions preserve wide tuples and affine offsets")
{
    RelationSignature signature = makeSignature(65, 65);
    auto identity = takeValue(GF2AffineRelation::identity(signature));
    auto form = identity.toGenerators();
    REQUIRE(form.getNumParameters() == 65);
    REQUIRE(form.getBasePoint() != nullptr);
    CHECK(*form.getBasePoint() == Vector(130));
    for (size_t i = 0; i < 65; ++i) {
        Vector expected(130);
        REQUIRE(llvm::succeeded(expected.setBit(i)));
        REQUIRE(llvm::succeeded(expected.setBit(65 + i)));
        CHECK(form.getDirections()[i] == expected);
    }
    CHECK(GF2AffineRelation::fromGenerators(form) == identity);

    RelationSignature singletonSignature = makeSignature(1, 128);
    Vector point(129);
    REQUIRE(llvm::succeeded(point.setBit(64)));
    REQUIRE(llvm::succeeded(point.setBit(128)));
    auto singleton =
        takeValue(AffineGeneratorForm::create(singletonSignature, point, {}));
    auto roundTrip =
        GF2AffineRelation::fromGenerators(singleton).toGenerators();
    REQUIRE(roundTrip.getBasePoint() != nullptr);
    CHECK(*roundTrip.getBasePoint() == point);
    CHECK(roundTrip.getNumParameters() == 0);
}

TEST_CASE(
    "GF2 constraint parameterizations match independently enumerated solutions")
{
    for (size_t coordinates = 0; coordinates <= 3; ++coordinates) {
        RelationSignature signature =
            makeSignature(coordinates / 2, coordinates - coordinates / 2);
        unsigned rowMask = (1u << (coordinates + 1)) - 1;
        for (size_t rows = 0; rows <= 3; ++rows) {
            for (unsigned encoded = 0;
                 encoded < (1u << ((coordinates + 1) * rows));
                 ++encoded) {
                CAPTURE(coordinates);
                CAPTURE(rows);
                CAPTURE(encoded);
                llvm::SmallVector<unsigned> masks;
                for (size_t row = 0; row < rows; ++row)
                    masks.push_back(
                        (encoded >> ((coordinates + 1) * row)) & rowMask);
                auto relation = fromMasks(signature, masks);
                auto form = relation.toGenerators();
                std::set<unsigned> expected;
                for (unsigned point = 0; point < (1u << coordinates); ++point)
                    if (satisfies(masks, coordinates, point))
                        expected.insert(point);
                auto generated = generatedPoints(form);
                CHECK(generated == expected);
                CHECK(form.isBottom() == expected.empty());
                CHECK(form.getSignature() == signature);
                CHECK(GF2AffineRelation::fromGenerators(form) == relation);
                if (!form.isBottom())
                    CHECK(generated.size() == (1u << form.getNumParameters()));
            }
        }
    }
}

TEST_CASE(
    "GF2 generator spans match canonical constraints for small affine spaces")
{
    for (size_t coordinates = 0; coordinates <= 3; ++coordinates) {
        RelationSignature signature = makeSignature(coordinates, 0);
        unsigned mask = (1u << coordinates) - 1;
        for (size_t count = 0; count <= 3; ++count) {
            for (unsigned encoded = 0; encoded < (1u << (coordinates * count));
                 ++encoded) {
                for (unsigned base = 0; base < (1u << coordinates); ++base) {
                    llvm::SmallVector<Vector> directions;
                    for (size_t i = 0; i < count; ++i)
                        directions.push_back(vectorFromMask(
                            coordinates,
                            (encoded >> (coordinates * i)) & mask));
                    auto form = takeValue(
                        AffineGeneratorForm::create(
                            signature,
                            vectorFromMask(coordinates, base),
                            directions));
                    auto expected = generatedPoints(form);
                    auto relation = GF2AffineRelation::fromGenerators(form);
                    auto parameterized = relation.toGenerators();
                    CHECK(generatedPoints(parameterized) == expected);
                    CHECK(
                        expected.size()
                        == (1u << parameterized.getNumParameters()));
                    CHECK(
                        GF2AffineRelation::fromGenerators(parameterized)
                        == relation);
                    for (unsigned point = 0; point < (1u << coordinates);
                         ++point)
                        CHECK(
                            containsMask(relation, point)
                            == expected.contains(point));
                }
            }
        }
    }
}

TEST_CASE("GF2 relation join matches finite affine hulls and lattice laws")
{
    for (size_t coordinates = 0; coordinates <= 3; ++coordinates) {
        auto signature =
            makeSignature(coordinates / 2, coordinates - coordinates / 2);
        auto spaces = smallRelations(signature);
        auto top = GF2AffineRelation::top(signature);
        auto bottom = GF2AffineRelation::bottom(signature);
        for (const auto &a : spaces) {
            CHECK(takeValue(a.relation.join(a.relation)) == a.relation);
            CHECK(takeValue(a.relation.join(bottom)) == a.relation);
            CHECK(takeValue(bottom.join(a.relation)) == a.relation);
            CHECK(takeValue(a.relation.join(top)) == top);
            CHECK(takeValue(top.join(a.relation)) == top);
            for (const auto &b : spaces) {
                auto joined = takeValue(a.relation.join(b.relation));
                auto expected = hull(a.points, b.points);
                CHECK(joined == takeValue(b.relation.join(a.relation)));
                CHECK(joined.getSignature() == signature);
                for (unsigned point = 0; point < (1u << coordinates); ++point)
                    CHECK(
                        containsMask(joined, point)
                        == expected.contains(point));
                for (unsigned point : a.points)
                    CHECK(containsMask(joined, point));
                for (unsigned point : b.points)
                    CHECK(containsMask(joined, point));
                // Exhaust associativity through two coordinates; check every
                // three-coordinate pair against the exact oracle above.
                if (coordinates > 2) continue;
                for (const auto &c : spaces) {
                    auto bc = takeValue(b.relation.join(c.relation));
                    CHECK(
                        takeValue(joined.join(c.relation))
                        == takeValue(a.relation.join(bc)));
                }
            }
        }
    }
}

TEST_CASE(
    "GF2 projection preserves requested signature order and validates slots")
{
    auto environment = makeEnvironment(6);
    auto signature =
        takeValue(RelationSignature::create(environment, {4, 0}, {5, 2}));
    auto relation = fromMasks(signature, {0b10011, 0b01100});
    auto snapshot = relation;
    auto projected = takeValue(relation.project({1, 0}, {1}));
    const auto &result = projected.getSignature();
    CHECK(result.getNumInputs() == 2);
    CHECK(result.getNumOutputs() == 1);
    CHECK(result.getInputSymbols() == llvm::ArrayRef<size_t>({0, 4}));
    CHECK(result.getOutputSymbols() == llvm::ArrayRef<size_t>({2}));
    CHECK(result.getEnvironment() == environment);
    CHECK(projected == fromMasks(result, {0b1011}));
    CHECK(takeValue(relation.project({0, 1}, {0, 1})) == relation);
    CHECK(takeValue(projected.project({0, 1}, {0})) == projected);
    CHECK(llvm::failed(relation.project({2}, {})));
    CHECK(llvm::failed(relation.project({}, {2})));
    CHECK(llvm::failed(relation.project({0, 0}, {})));
    CHECK(llvm::failed(relation.project({}, {1, 1})));
    auto bottom = GF2AffineRelation::bottom(signature);
    CHECK(llvm::failed(bottom.project({2}, {})));
    CHECK(llvm::failed(bottom.project({}, {0, 0})));
    CHECK(relation == snapshot);
    CHECK(environment.getNumSymbols() == 6);

    auto reversed =
        takeValue(RelationSignature::create(environment, {0, 4}, {5, 2}));
    auto unrelated = makeSignature(2, 2);
    CHECK(llvm::failed(relation.join(GF2AffineRelation::top(reversed))));
    CHECK(llvm::failed(bottom.join(GF2AffineRelation::bottom(unrelated))));
}

TEST_CASE("GF2 projection to no coordinates distinguishes empty and reachable")
{
    auto signature = makeSignature(1, 1);
    auto singleton = fromMasks(signature, {1, 2});
    auto empty = fromMasks(signature, {1, 5});
    REQUIRE(empty.isBottom());
    auto reachable = takeValue(singleton.project({}, {}));
    auto unreachable = takeValue(empty.project({}, {}));
    CHECK(reachable.getSignature().getNumCoordinates() == 0);
    CHECK(unreachable.getSignature() == reachable.getSignature());
    CHECK(reachable.isTop());
    CHECK_FALSE(reachable.isBottom());
    CHECK(unreachable.isBottom());
    CHECK_FALSE(unreachable.isTop());
    CHECK(takeValue(reachable.contains({}, {})));
    CHECK_FALSE(takeValue(unreachable.contains({}, {})));
    CHECK(
        takeValue(GF2AffineRelation::top(signature).project({}, {}))
        == reachable);
    CHECK(takeValue(empty.project({}, {0})).isBottom());
    CHECK(takeValue(reachable.join(unreachable)) == reachable);
}

TEST_CASE("GF2 identity versus exchange preserves joint XOR through join")
{
    auto signature = makeSignature(2, 2);
    auto identity = takeValue(GF2AffineRelation::identity(signature));
    auto exchange = fromMasks(signature, {0b01001, 0b00110});
    auto joined = takeValue(identity.join(exchange));
    CHECK(joined == fromMasks(signature, {0b01111}));
    CHECK(joined.getNumConstraints() == 1);
    // Independent output projections would lose the joint XOR invariant.
    CHECK(takeValue(joined.project({0, 1}, {0})).isTop());
    CHECK(takeValue(joined.project({0, 1}, {1})).isTop());
    CHECK_FALSE(joined.isTop());

    auto equalInputs = equation(signature, 0b00011);
    auto restrictedIdentity = takeValue(identity.restrict({equalInputs}));
    auto restrictedExchange = takeValue(exchange.restrict({equalInputs}));
    auto beforeHull = takeValue(restrictedIdentity.join(restrictedExchange));
    auto afterHull = takeValue(joined.restrict({equalInputs}));
    CHECK(restrictedIdentity == restrictedExchange);
    CHECK(beforeHull == restrictedIdentity);
    CHECK_FALSE(beforeHull == afterHull);
    CHECK(takeValue(afterHull.contains({false, false}, {true, true})));
    CHECK_FALSE(takeValue(beforeHull.contains({false, false}, {true, true})));
}

TEST_CASE("GF2 projection preserves historical predicate correlations")
{
    // The tuple is (a,p,q,b), with p=a and q=a XOR b. Retain (p,q,b).
    auto signature = makeSignature(0, 4);
    auto relation = fromMasks(signature, {0b00011, 0b01101});
    auto projected = takeValue(relation.project({}, {1, 2, 3}));
    CHECK(
        projected.getSignature().getOutputSymbols()
        == llvm::ArrayRef<size_t>({1, 2, 3}));
    CHECK(projected == fromMasks(projected.getSignature(), {0b0111}));
    for (unsigned point = 0; point < 8; ++point)
        CHECK(containsMask(projected, point) == satisfies({0b0111}, 3, point));
}

TEST_CASE(
    "GF2 projections match exact finite sets for all small coordinate orders")
{
    // Cover every affine space in up to three total coordinates, every
    // input/output partition, and every ordered subset within each partition.
    for (size_t coordinates = 0; coordinates <= 3; ++coordinates) {
        for (size_t inputs = 0; inputs <= coordinates; ++inputs) {
            auto signature = makeSignature(inputs, coordinates - inputs);
            auto spaces = smallRelations(signature);
            for (const auto &inputSlots : retainedOrders(inputs)) {
                for (const auto &outputSlots :
                     retainedOrders(coordinates - inputs)) {
                    for (const auto &space : spaces) {
                        auto projected = takeValue(
                            space.relation.project(inputSlots, outputSlots));
                        auto expected = gf2_test::project(
                            space.points,
                            inputs,
                            coordinates - inputs,
                            inputSlots,
                            outputSlots);
                        CHECK(
                            projected.getSignature().getNumInputs()
                            == inputSlots.size());
                        CHECK(
                            projected.getSignature().getNumOutputs()
                            == outputSlots.size());
                        for (size_t i = 0; i < inputSlots.size(); ++i)
                            CHECK(
                                projected.getSignature().getInputSymbols()[i]
                                == signature.getInputSymbols()[inputSlots[i]]);
                        for (size_t i = 0; i < outputSlots.size(); ++i)
                            CHECK(
                                projected.getSignature().getOutputSymbols()[i]
                                == signature
                                       .getOutputSymbols()[outputSlots[i]]);
                        for (unsigned point = 0;
                             point
                             < (1u << (inputSlots.size() + outputSlots.size()));
                             ++point)
                            CHECK(
                                containsMask(projected, point)
                                == expected.contains(point));
                    }
                }
            }
        }
    }
}

TEST_CASE("GF2 hull and projection preserve coordinates beyond packed words")
{
    auto signature = makeSignature(65, 65);
    auto identity = takeValue(GF2AffineRelation::identity(signature));
    auto projected = takeValue(identity.project({64, 0}, {0, 64}));
    CHECK(
        projected.getSignature().getInputSymbols()
        == llvm::ArrayRef<size_t>({64, 0}));
    CHECK(
        projected.getSignature().getOutputSymbols()
        == llvm::ArrayRef<size_t>({65, 129}));
    CHECK(projected == fromMasks(projected.getSignature(), {0b01001, 0b00110}));

    auto wide = makeSignature(1, 128);
    auto zero = GF2AffineRelation::fromGenerators(
        takeValue(AffineGeneratorForm::create(wide, Vector(129), {})));
    Vector base(129);
    REQUIRE(llvm::succeeded(base.setBit(128)));
    auto one = GF2AffineRelation::fromGenerators(
        takeValue(AffineGeneratorForm::create(wide, base, {})));
    auto joined = takeValue(zero.join(one));
    CHECK(joined.getNumConstraints() == 128);
    auto form = joined.toGenerators();
    REQUIRE(form.getNumParameters() == 1);
    CHECK(form.getDirections()[0] == base);
}

TEST_CASE("GF2 composition matches enumerated relational composition")
{
    for (size_t inputs = 0; inputs <= 2; ++inputs)
        for (size_t intermediate = 0; intermediate <= 2; ++intermediate)
            for (size_t outputs = 0; outputs <= 2; ++outputs) {
                if (inputs + intermediate > 3 || intermediate + outputs > 3)
                    continue;
                auto leftSignature = makeSignature(inputs, intermediate);
                auto rightSignature = makeSignature(intermediate, outputs);
                auto resultSignature = makeSignature(inputs, outputs);
                auto leftRelations = smallRelations(leftSignature);
                auto rightRelations = smallRelations(rightSignature);
                for (const auto &left : leftRelations)
                    for (const auto &right : rightRelations) {
                        auto expected = gf2_test::compose(
                            left.points,
                            right.points,
                            inputs,
                            intermediate,
                            outputs);
                        auto result = takeValue(left.relation.compose(
                            right.relation,
                            resultSignature));
                        CHECK(result.getSignature() == resultSignature);
                        CHECK(result.isBottom() == expected.empty());
                        for (unsigned point = 0;
                             point < (1u << (inputs + outputs));
                             ++point)
                            CHECK(
                                containsMask(result, point)
                                == expected.contains(point));
                    }
            }
}

TEST_CASE("GF2 composition obeys identity and bottom laws for unequal arities")
{
    for (size_t inputs = 0; inputs <= 2; ++inputs)
        for (size_t outputs = 0; outputs <= 2; ++outputs) {
            if (inputs + outputs > 3) continue;
            auto signature = makeSignature(inputs, outputs);
            auto leftSignature = makeSignature(inputs, inputs);
            auto rightSignature = makeSignature(outputs, outputs);
            auto leftIdentity =
                takeValue(GF2AffineRelation::identity(leftSignature));
            auto rightIdentity =
                takeValue(GF2AffineRelation::identity(rightSignature));
            for (const auto &entry : smallRelations(signature)) {
                CHECK(
                    takeValue(leftIdentity.compose(entry.relation, signature))
                    == entry.relation);
                CHECK(
                    takeValue(entry.relation.compose(rightIdentity, signature))
                    == entry.relation);
                CHECK(takeValue(
                          GF2AffineRelation::bottom(leftSignature)
                              .compose(entry.relation, signature))
                          .isBottom());
                CHECK(takeValue(entry.relation.compose(
                                    GF2AffineRelation::bottom(rightSignature),
                                    signature))
                          .isBottom());
            }
        }
}

TEST_CASE("GF2 composition is associative across independent signatures")
{
    for (auto [firstMiddle, secondMiddle] : {
             std::pair{1u, 1u},
             std::pair{2u, 0u}
    }) {
        gf2_test::checkBudget({1, firstMiddle, secondMiddle, 1});
        auto first = smallRelations(makeSignature(1, firstMiddle));
        auto second = smallRelations(makeSignature(firstMiddle, secondMiddle));
        auto third = smallRelations(makeSignature(secondMiddle, 1));
        auto leftSignature = makeSignature(1, secondMiddle);
        auto rightSignature = makeSignature(firstMiddle, 1);
        auto resultSignature = makeSignature(1, 1);
        for (const auto &a : first)
            for (const auto &b : second)
                for (const auto &c : third) {
                    auto ab = takeValue(
                        a.relation.compose(b.relation, leftSignature));
                    auto bc = takeValue(
                        b.relation.compose(c.relation, rightSignature));
                    auto left =
                        takeValue(ab.compose(c.relation, resultSignature));
                    auto right =
                        takeValue(a.relation.compose(bc, resultSignature));
                    CHECK(left == right);
                    auto expected = gf2_test::compose(
                        gf2_test::compose(
                            a.points,
                            b.points,
                            1,
                            firstMiddle,
                            secondMiddle),
                        c.points,
                        1,
                        secondMiddle,
                        1);
                    for (unsigned point = 0; point < 4; ++point)
                        CHECK(
                            containsMask(left, point)
                            == expected.contains(point));
                }
    }
}

TEST_CASE("GF2 composition preserves shared outputs and input restrictions")
{
    // R(x,u0,u1): x=1 and u0=u1, with one shared free output parameter.
    auto left = fromMasks(makeSignature(1, 2), {0b1001, 0b0110});
    // S(u0,u1,y): y=u0 XOR u1.
    auto right = fromMasks(makeSignature(2, 1), {0b0111});
    auto resultSignature = makeSignature(1, 1);
    CHECK(
        takeValue(left.compose(right, resultSignature))
        == fromMasks(resultSignature, {0b101, 0b010}));

    // Individually reachable relations can have incompatible intermediate sets.
    auto zero = fromMasks(makeSignature(0, 1), {0b01});
    auto requiresOne = fromMasks(makeSignature(1, 0), {0b11});
    CHECK(takeValue(zero.compose(requiresOne, makeSignature(0, 0))).isBottom());
}

TEST_CASE("GF2 composition freshens local choices and repeated occurrences")
{
    auto source = makeSignature(0, 2);
    auto left = GF2AffineRelation::fromGenerators(takeValue(
        AffineGeneratorForm::create(
            source,
            Vector(2),
            {vectorFromMask(2, 3)})));
    // The first local parameter is independent of the first parameter in R.
    // S passes u0 through and supplies a fresh, independent second output.
    auto nextSignature = makeSignature(2, 2);
    auto right = GF2AffineRelation::fromGenerators(takeValue(
        AffineGeneratorForm::create(
            nextSignature,
            Vector(4),
            {vectorFromMask(4, 8),
             vectorFromMask(4, 5),
             vectorFromMask(4, 2)})));
    CHECK(takeValue(left.compose(right, source)).isTop());

    // Self-composition must distinguish X, U and Y even when both operands
    // are the very same object and the result reuses its environment.
    auto signature = makeSignature(1, 1);
    auto flip = fromMasks(signature, {0b111});
    CHECK(
        takeValue(flip.compose(flip, signature))
        == takeValue(GF2AffineRelation::identity(signature)));
    CHECK(flip == fromMasks(signature, {0b111}));
    CHECK(signature.getEnvironment().getNumSymbols() == 2);
    CHECK(source.getEnvironment().getNumSymbols() == 2);
    CHECK(nextSignature.getEnvironment().getNumSymbols() == 4);
}

TEST_CASE("GF2 composition aligns permuted and alpha renamed coordinates")
{
    auto environment = makeEnvironment(12);
    auto leftSignature =
        takeValue(RelationSignature::create(environment, {8}, {3, 10}));
    // Reuse source symbol 8 in a different role. Only slot pairs define U.
    auto rightSignature =
        takeValue(RelationSignature::create(environment, {8, 2}, {5}));
    auto resultSignature =
        takeValue(RelationSignature::create(environment, {11}, {0}));
    auto left = fromMasks(leftSignature, {0b011, 0b1101});
    auto right = fromMasks(rightSignature, {0b111});
    auto result = takeValue(left.compose(right, resultSignature));
    auto renamedLeft = fromMasks(makeSignature(1, 2), {0b011, 0b1101});
    auto renamedRight = fromMasks(makeSignature(2, 1), {0b111});
    CHECK(
        result
        == takeValue(renamedLeft.compose(renamedRight, resultSignature)));
    // u0=x, u1=x XOR 1, hence y=1 independently of x.
    CHECK(result == fromMasks(resultSignature, {0b110}));
    CHECK(environment.getNumSymbols() == 12);
}

TEST_CASE("GF2 composition rejects invalid boundary and result arities")
{
    for (bool bottom : {false, true}) {
        auto signature = makeSignature(1, 2);
        auto left = bottom ? GF2AffineRelation::bottom(signature)
                           : GF2AffineRelation::top(signature);
        auto right = GF2AffineRelation::top(makeSignature(2, 1));
        CHECK(
            llvm::failed(left.compose(
                GF2AffineRelation::top(makeSignature(1, 1)),
                makeSignature(1, 1))));
        CHECK(llvm::failed(left.compose(right, makeSignature(0, 1))));
        CHECK(llvm::failed(left.compose(right, makeSignature(1, 2))));
        CHECK(llvm::failed(left.compose(right, makeSignature(2, 0))));
    }
    auto empty = makeSignature(0, 0);
    CHECK(takeValue(
              GF2AffineRelation::top(empty).compose(
                  GF2AffineRelation::top(empty),
                  empty))
              .isTop());
    CHECK(takeValue(
              GF2AffineRelation::bottom(empty).compose(
                  GF2AffineRelation::top(empty),
                  empty))
              .isBottom());
}

TEST_CASE("GF2 composition maps coordinates across packed word boundaries")
{
    auto signature = makeSignature(65, 65);
    auto identity = takeValue(GF2AffineRelation::identity(signature));
    auto independentIdentity =
        takeValue(GF2AffineRelation::identity(makeSignature(65, 65)));
    CHECK(
        takeValue(identity.compose(independentIdentity, signature))
        == identity);
    CHECK(signature.getEnvironment().getNumSymbols() == 130);
}

TEST_CASE("GF2 predicate queries match exhaustive point evaluation")
{
    // The bound is total input/output coordinates, not bits per side.
    for (size_t coordinates = 0; coordinates <= 3; ++coordinates) {
        auto signature =
            makeSignature(coordinates / 2, coordinates - coordinates / 2);
        for (const auto &entry : smallRelations(signature)) {
            std::vector<AffineExpr> predicates;
            std::vector<std::optional<AffineExpr>> normalized;
            std::vector<gf2_test::Points> truthTables;
            for (unsigned mask = 0; mask < (1u << (coordinates + 1)); ++mask) {
                auto predicate = equation(signature, mask);
                auto normal = takeValue(entry.relation.normalize(predicate));
                auto truthTable =
                    gf2_test::predicateValues(mask, coordinates, entry.points);
                for (unsigned point : entry.points) {
                    bool value = !satisfies({mask}, coordinates, point);
                    REQUIRE(normal.has_value());
                    bool normalizedValue = normal->getConstant();
                    for (size_t slot = 0; slot < coordinates; ++slot)
                        normalizedValue ^= takeValue(normal->getCoefficient(
                                               signature.getSymbols()[slot]))
                                           && ((point >> slot) & 1);
                    CHECK(normalizedValue == value);
                }
                CHECK(normal.has_value() == !entry.points.empty());
                if (normal)
                    CHECK(
                        takeValue(entry.relation.normalize(*normal)) == normal);
                CHECK(
                    takeValue(entry.relation.proveZero(predicate))
                    == (entry.points.empty() ? PredicateProof::Unreachable
                        : truthTable.empty() ? PredicateProof::Proven
                                             : PredicateProof::NotProven));
                predicates.push_back(predicate);
                normalized.push_back(normal);
                truthTables.push_back(truthTable);
            }
            for (size_t left = 0; left < predicates.size(); ++left)
                for (size_t right = 0; right < predicates.size(); ++right) {
                    bool equal = truthTables[left] == truthTables[right];
                    CHECK(
                        takeValue(entry.relation.proveEqual(
                            predicates[left],
                            predicates[right]))
                        == (entry.points.empty() ? PredicateProof::Unreachable
                            : equal              ? PredicateProof::Proven
                                                 : PredicateProof::NotProven));
                    if (!entry.points.empty())
                        CHECK((normalized[left] == normalized[right]) == equal);
                }
        }
    }
}

TEST_CASE("GF2 predicate normalization preserves constants and complements")
{
    auto signature = makeSignature(1, 1);
    auto x = equation(signature, 0b001);
    auto y = equation(signature, 0b010);
    auto complementY = equation(signature, 0b110);
    auto zero = AffineExpr::zero(signature.getEnvironment());
    auto one = AffineExpr::one(signature.getEnvironment());
    auto relation = fromMasks(signature, {0b111});
    CHECK_FALSE(x == complementY);
    CHECK(
        takeValue(relation.normalize(x))
        == std::optional<AffineExpr>(complementY));
    CHECK(
        takeValue(relation.proveEqual(x, complementY))
        == PredicateProof::Proven);
    CHECK(takeValue(relation.proveEqual(x, y)) == PredicateProof::NotProven);
    CHECK(takeValue(relation.proveZero(x)) == PredicateProof::NotProven);
    CHECK(takeValue(relation.proveZero(zero)) == PredicateProof::Proven);
    CHECK(takeValue(relation.proveZero(one)) == PredicateProof::NotProven);
    CHECK(
        takeValue(relation.normalize(zero)) == std::optional<AffineExpr>(zero));
    CHECK(takeValue(relation.normalize(one)) == std::optional<AffineExpr>(one));
    auto restricted =
        takeValue(relation.restrict({equation(signature, 0b110)}));
    CHECK(
        takeValue(restricted.normalize(x)) == std::optional<AffineExpr>(zero));
    CHECK(takeValue(restricted.normalize(y)) == std::optional<AffineExpr>(one));
    CHECK(takeValue(restricted.proveZero(x)) == PredicateProof::Proven);
    CHECK(takeValue(restricted.proveEqual(y, one)) == PredicateProof::Proven);
    CHECK(takeValue(relation.proveZero(x)) == PredicateProof::NotProven);
}

TEST_CASE("GF2 predicate normalization follows canonical signature order")
{
    auto environment = makeEnvironment(9);
    auto signature =
        takeValue(RelationSignature::create(environment, {4, 1}, {7}));
    auto relation = fromMasks(signature, {0b1111});
    auto x = equation(signature, 0b0001);
    auto remainder = equation(signature, 0b1110);
    CHECK(
        takeValue(relation.normalize(x))
        == std::optional<AffineExpr>(remainder));
    auto first = fromMasks(signature, {0b0011, 0b1101});
    auto reordered = fromMasks(signature, {0b1110, 0b1101, 0b0011, 0b1101, 0});
    CHECK(first == reordered);
    for (unsigned mask = 0; mask < 16; ++mask)
        CHECK(
            takeValue(first.normalize(equation(signature, mask)))
            == takeValue(reordered.normalize(equation(signature, mask))));
    auto top = GF2AffineRelation::top(signature);
    CHECK(takeValue(top.normalize(x)) == std::optional<AffineExpr>(x));
    CHECK(environment.addSymbol() == 9);
    CHECK(
        takeValue(relation.normalize(x))
        == std::optional<AffineExpr>(remainder));
}

TEST_CASE("GF2 predicate queries reject incompatible and unlisted symbols")
{
    auto environment = makeEnvironment(4);
    auto signature =
        takeValue(RelationSignature::create(environment, {2}, {0}));
    auto foreign = makeSignature(1, 1);
    auto localZero = AffineExpr::zero(environment);
    auto unlisted = takeValue(AffineExpr::variable(environment, 1));
    auto foreignZero = AffineExpr::zero(foreign.getEnvironment());
    auto foreignX = equation(foreign, 0b01);
    for (const auto &relation :
         {GF2AffineRelation::top(signature),
          GF2AffineRelation::bottom(signature)}) {
        for (const auto &invalid : {unlisted, foreignZero, foreignX}) {
            CHECK(llvm::failed(relation.normalize(invalid)));
            CHECK(llvm::failed(relation.proveZero(invalid)));
            CHECK(llvm::failed(relation.proveEqual(invalid, localZero)));
            CHECK(llvm::failed(relation.proveEqual(localZero, invalid)));
            CHECK(llvm::failed(relation.proveEqual(invalid, invalid)));
        }
    }
    // Explicit translation makes a foreign expression a valid local predicate.
    auto translated = takeValue(foreignX.translate(environment, {2, 0}));
    auto identity = takeValue(GF2AffineRelation::identity(signature));
    CHECK(
        takeValue(identity.proveEqual(translated, equation(signature, 0b10)))
        == PredicateProof::Proven);
}

TEST_CASE("GF2 predicate queries distinguish unreachable from reachable proofs")
{
    auto signature = makeSignature(0, 0);
    auto zero = AffineExpr::zero(signature.getEnvironment());
    auto one = AffineExpr::one(signature.getEnvironment());
    auto bottom = GF2AffineRelation::bottom(signature);
    auto reachable = GF2AffineRelation::top(signature);
    CHECK_FALSE(takeValue(bottom.normalize(zero)).has_value());
    CHECK_FALSE(takeValue(bottom.normalize(one)).has_value());
    CHECK(takeValue(bottom.proveZero(zero)) == PredicateProof::Unreachable);
    CHECK(takeValue(bottom.proveZero(one)) == PredicateProof::Unreachable);
    CHECK(
        takeValue(bottom.proveEqual(zero, one)) == PredicateProof::Unreachable);
    CHECK(takeValue(reachable.proveZero(zero)) == PredicateProof::Proven);
    CHECK(takeValue(reachable.proveZero(one)) == PredicateProof::NotProven);
    CHECK(
        takeValue(reachable.proveEqual(zero, one))
        == PredicateProof::NotProven);
}

TEST_CASE(
    "GF2 predicate proofs weaken after hull without permanent identification")
{
    auto signature = makeSignature(2, 2);
    auto identity = takeValue(GF2AffineRelation::identity(signature));
    auto exchange = fromMasks(signature, {0b1001, 0b0110});
    auto x0 = equation(signature, 0b0001);
    auto y0 = equation(signature, 0b0100);
    auto inputXor = equation(signature, 0b0011);
    auto outputXor = equation(signature, 0b1100);
    auto saved = takeValue(identity.normalize(x0));
    CHECK(saved == takeValue(identity.normalize(y0)));
    CHECK(takeValue(identity.proveEqual(x0, y0)) == PredicateProof::Proven);
    auto grown = takeValue(identity.join(exchange));
    CHECK_FALSE(identity == grown);
    CHECK(takeValue(grown.proveEqual(x0, y0)) == PredicateProof::NotProven);
    CHECK(takeValue(grown.normalize(x0)) != takeValue(grown.normalize(y0)));
    CHECK(
        takeValue(grown.proveEqual(inputXor, outputXor))
        == PredicateProof::Proven);
    CHECK(
        takeValue(grown.normalize(inputXor))
        == takeValue(grown.normalize(outputXor)));
    CHECK(saved == takeValue(identity.normalize(x0)));
    CHECK(takeValue(identity.proveEqual(x0, y0)) == PredicateProof::Proven);
    CHECK_FALSE(x0 == y0);
}

TEST_CASE("GF2 predicate normalization spans packed word boundaries")
{
    auto signature = makeSignature(65, 65);
    auto relation = takeValue(GF2AffineRelation::identity(signature));
    const auto &environment = signature.getEnvironment();
    for (size_t slot : {size_t(0), size_t(63), size_t(64)}) {
        auto input = takeValue(
            AffineExpr::variable(
                environment,
                signature.getInputSymbols()[slot]));
        auto output = takeValue(
            AffineExpr::variable(
                environment,
                signature.getOutputSymbols()[slot]));
        CHECK(
            takeValue(relation.normalize(input))
            == std::optional<AffineExpr>(output));
        CHECK(
            takeValue(relation.proveEqual(input, output))
            == PredicateProof::Proven);
        auto complemented =
            takeValue(output.xorWith(AffineExpr::one(environment)));
        CHECK(
            takeValue(relation.proveEqual(input, complemented))
            == PredicateProof::NotProven);
    }
}

TEST_CASE("GF2 application matches enumerated caller and relation pairs")
{
    // Exhaust all affine incoming tuples over at most one caller coordinate,
    // all caller contexts, and relations with at most three total coordinates.
    for (size_t callerCoordinates = 0; callerCoordinates <= 1;
         ++callerCoordinates)
        for (size_t inputs = 0; inputs <= 2; ++inputs)
            for (size_t outputs = 0; outputs <= 2; ++outputs) {
                if (inputs + outputs > 3) continue;
                auto callerSignature = makeSignature(callerCoordinates, 0);
                auto formalSignature = makeSignature(inputs, outputs);
                auto resultSignature =
                    makeSignature(callerCoordinates, outputs);
                auto callers = smallRelations(callerSignature);
                auto relations = smallRelations(formalSignature);
                for (unsigned encoding = 0;
                     encoding < (1u << ((callerCoordinates + 1) * inputs));
                     ++encoding) {
                    llvm::SmallVector<unsigned> masks;
                    llvm::SmallVector<AffineExpr> incoming;
                    for (size_t i = 0; i < inputs; ++i) {
                        unsigned mask =
                            (encoding >> ((callerCoordinates + 1) * i))
                            & ((1u << (callerCoordinates + 1)) - 1);
                        masks.push_back(mask);
                        incoming.push_back(equation(callerSignature, mask));
                    }
                    for (const auto &caller : callers)
                        for (const auto &relation : relations) {
                            auto expected = gf2_test::apply(
                                caller.points,
                                relation.points,
                                callerCoordinates,
                                outputs,
                                masks);
                            auto result = takeValue(relation.relation.apply(
                                incoming,
                                caller.relation,
                                resultSignature));
                            CHECK(
                                result.relation.getSignature()
                                == resultSignature);
                            checkApplication(result, expected);
                        }
                }
            }
}

TEST_CASE("GF2 application substitutes equal inputs into functional relations")
{
    auto callerSignature = makeSignature(1, 0);
    auto caller = GF2AffineRelation::top(callerSignature);
    auto a = equation(callerSignature, 0b01);
    auto formalSignature = makeSignature(2, 2);
    auto identity = takeValue(GF2AffineRelation::identity(formalSignature));
    auto resultSignature = makeSignature(1, 2);
    auto result = takeValue(identity.apply({a, a}, caller, resultSignature));
    checkApplication(result, {0b000, 0b111});
    REQUIRE(result.parameterization.has_value());
    CHECK(result.parameterization->localSymbols.empty());
    CHECK(
        result.parameterization->outputs[0]
        == result.parameterization->outputs[1]);
    auto cnot = fromMasks(formalSignature, {0b0101, 0b1011});
    auto cancelled = takeValue(cnot.apply({a, a}, caller, resultSignature));
    checkApplication(cancelled, {0b000, 0b011});
    REQUIRE(cancelled.parameterization.has_value());
    CHECK(
        cancelled.parameterization->outputs[1]
        == AffineExpr::zero(cancelled.parameterization->environment));
    CHECK(callerSignature.getEnvironment().getNumSymbols() == 1);
}

TEST_CASE("GF2 application supports total parameterized affine relations")
{
    auto formalSignature = makeSignature(2, 2);
    // Y0=X0 XOR X1 XOR Z XOR 1; Y1=X1 XOR Z. Columns correspond
    // jointly to X0, X1, and the shared local Z. This relation is total
    // and non-functional, rather than two independent output choices.
    auto formal = GF2AffineRelation::fromGenerators(takeValue(
        AffineGeneratorForm::create(
            formalSignature,
            vectorFromMask(4, 4),
            {vectorFromMask(4, 5),
             vectorFromMask(4, 14),
             vectorFromMask(4, 12)})));
    auto callerSignature = makeSignature(2, 0);
    auto caller = GF2AffineRelation::top(callerSignature);
    // Substitute X0=a XOR b XOR 1, X1=b directly in the documented formula.
    auto result = takeValue(formal.apply(
        {equation(callerSignature, 0b111), equation(callerSignature, 0b010)},
        caller,
        makeSignature(2, 2)));
    std::set<unsigned> expected;
    for (unsigned a = 0; a < 2; ++a)
        for (unsigned b = 0; b < 2; ++b)
            for (unsigned z = 0; z < 2; ++z)
                expected.insert(a | (b << 1) | ((a ^ z) << 2) | ((b ^ z) << 3));
    checkApplication(result, expected);
    REQUIRE(result.parameterization.has_value());
    CHECK(result.parameterization->localSymbols.size() == 1);
    CHECK(
        takeValue(result.relation.proveZero(
            equation(result.relation.getSignature(), 0b1111)))
        == PredicateProof::Proven);
}

TEST_CASE("GF2 application returns path restrictions and infeasibility")
{
    auto callerSignature = makeSignature(1, 1);
    auto caller = GF2AffineRelation::top(callerSignature);
    auto a = equation(callerSignature, 0b001);
    auto b = equation(callerSignature, 0b010);
    // R requires X0=X1 and returns Y=X0.
    auto formal = fromMasks(makeSignature(2, 1), {0b011, 0b101});
    auto resultSignature = makeSignature(2, 1);
    auto result = takeValue(formal.apply({a, b}, caller, resultSignature));
    checkApplication(result, {0b000, 0b111});
    auto path = takeValue(result.relation.project({0, 1}, {}));
    CHECK(path == fromMasks(path.getSignature(), {0b011}));
    CHECK(caller.isTop());
    auto unequal = fromMasks(callerSignature, {0b111});
    checkApplication(
        takeValue(formal.apply({a, b}, unequal, resultSignature)),
        {});
    checkApplication(
        takeValue(formal.apply(
            {AffineExpr::zero(callerSignature.getEnvironment()),
             AffineExpr::one(callerSignature.getEnvironment())},
            caller,
            resultSignature)),
        {});
    checkApplication(
        takeValue(formal.apply(
            {a, b},
            GF2AffineRelation::bottom(callerSignature),
            resultSignature)),
        {});
    checkApplication(
        takeValue(
            GF2AffineRelation::bottom(formal.getSignature())
                .apply({a, b}, caller, resultSignature)),
        {});
}

TEST_CASE("GF2 application retains history and maps permuted coordinates")
{
    auto callerEnvironment = makeEnvironment(6);
    auto callerSignature =
        takeValue(RelationSignature::create(callerEnvironment, {4, 1}, {0}));
    // Caller coordinates are (a,b,p), with historical p=a and current a XOR b.
    auto caller = fromMasks(callerSignature, {0b0101});
    auto current = equation(callerSignature, 0b0011);
    auto formal = takeValue(GF2AffineRelation::identity(makeSignature(1, 1)));
    auto resultEnvironment = makeEnvironment(8);
    auto resultSignature =
        takeValue(RelationSignature::create(resultEnvironment, {7, 2, 5}, {0}));
    auto result = takeValue(formal.apply({current}, caller, resultSignature));
    std::set<unsigned> expected;
    for (unsigned a = 0; a < 2; ++a)
        for (unsigned b = 0; b < 2; ++b)
            expected.insert(a | (b << 1) | (a << 2) | ((a ^ b) << 3));
    checkApplication(result, expected);
    auto retained = takeValue(result.relation.project({1, 2}, {0}));
    CHECK(
        takeValue(retained.proveZero(equation(retained.getSignature(), 0b111)))
        == PredicateProof::Proven);
    CHECK(callerEnvironment.getNumSymbols() == 6);
    CHECK(resultEnvironment.getNumSymbols() == 8);
    CHECK(current == equation(callerSignature, 0b0011));
}

TEST_CASE("GF2 application freshens choices across repeated applications")
{
    auto emptyCallerSignature = makeSignature(0, 0);
    auto emptyCaller = GF2AffineRelation::top(emptyCallerSignature);
    auto shared = fromMasks(makeSignature(0, 2), {0b11});
    auto first = takeValue(shared.apply({}, emptyCaller, makeSignature(0, 2)));
    auto again =
        takeValue(shared.apply({}, emptyCaller, first.relation.getSignature()));
    checkApplication(first, {0b00, 0b11});
    checkApplication(again, {0b00, 0b11});
    REQUIRE(first.parameterization.has_value());
    REQUIRE(again.parameterization.has_value());
    CHECK_FALSE(
        first.parameterization->environment
        == again.parameterization->environment);
    CHECK_FALSE(
        first.parameterization->outputs[0]
        == again.parameterization->outputs[0]);
    // Retain the first invocation's pair as caller history. The second pair
    // shares its own choice, independently of the first invocation's choice.
    auto second =
        takeValue(shared.apply({}, first.relation, makeSignature(2, 2)));
    checkApplication(second, {0b0000, 0b0011, 0b1100, 0b1111});
    REQUIRE(second.parameterization.has_value());
    auto caller = AffineExpr::variable(
        second.parameterization->environment,
        second.parameterization->callerSymbols[0]);
    CHECK_FALSE(takeValue(caller) == second.parameterization->outputs[0]);
}

TEST_CASE("GF2 application validates scopes and arities even for bottom")
{
    auto callerEnvironment = makeEnvironment(3);
    auto callerSignature =
        takeValue(RelationSignature::create(callerEnvironment, {2}, {0}));
    auto formalSignature = makeSignature(1, 1);
    auto resultSignature = makeSignature(2, 1);
    auto valid = equation(callerSignature, 0b001);
    auto unlisted = takeValue(AffineExpr::variable(callerEnvironment, 1));
    auto foreign = AffineExpr::zero(makeEnvironment(3));
    for (const auto &caller :
         {GF2AffineRelation::top(callerSignature),
          GF2AffineRelation::bottom(callerSignature)})
        for (const auto &formal :
             {GF2AffineRelation::top(formalSignature),
              GF2AffineRelation::bottom(formalSignature)}) {
            CHECK(llvm::failed(formal.apply({}, caller, resultSignature)));
            CHECK(
                llvm::failed(
                    formal.apply({valid, valid}, caller, resultSignature)));
            CHECK(
                llvm::failed(
                    formal.apply({unlisted}, caller, resultSignature)));
            CHECK(
                llvm::failed(formal.apply({foreign}, caller, resultSignature)));
            CHECK(
                llvm::failed(
                    formal.apply({valid}, caller, makeSignature(1, 1))));
            CHECK(
                llvm::failed(
                    formal.apply({valid}, caller, makeSignature(2, 0))));
        }
    CHECK(callerEnvironment.getNumSymbols() == 3);
}

TEST_CASE("GF2 application preserves caller coordinates across packed words")
{
    auto callerSignature = makeSignature(65, 0);
    auto caller = GF2AffineRelation::top(callerSignature);
    auto formal = takeValue(GF2AffineRelation::identity(makeSignature(1, 1)));
    auto incoming =
        takeValue(AffineExpr::variable(callerSignature.getEnvironment(), 64));
    auto resultSignature = makeSignature(65, 1);
    auto result = takeValue(formal.apply({incoming}, caller, resultSignature));
    auto output =
        takeValue(AffineExpr::variable(resultSignature.getEnvironment(), 65));
    auto retained =
        takeValue(AffineExpr::variable(resultSignature.getEnvironment(), 64));
    CHECK(
        takeValue(result.relation.proveEqual(retained, output))
        == PredicateProof::Proven);
    REQUIRE(result.parameterization.has_value());
    CHECK(result.parameterization->localSymbols.empty());
    CHECK(result.parameterization->callerSymbols.size() == 65);
    CHECK(
        result.parameterization->outputs[0]
        == takeValue(
            AffineExpr::variable(
                result.parameterization->environment,
                result.parameterization->callerSymbols[64])));
    CHECK(callerSignature.getEnvironment().getNumSymbols() == 65);
}

TEST_CASE(
    "GF2 kernel acceptance cross-checks deterministic systems within eight "
    "coordinates")
{
    // X has two bits, U three, and Y three: composition involves eight total
    // coordinates. Each selected system has at most two independent choices.
    // This fixed scalar generator does not depend on library distributions.
    uint32_t state = 0x6a09e667;
    auto next = [&]() {
        state = state * 1664525u + 1013904223u;
        return state >> 16;
    };
    auto equations = [&](size_t coordinates) {
        llvm::SmallVector<unsigned> masks;
        unsigned base = next() & ((1u << coordinates) - 1);
        for (size_t pivot = 0; pivot + 2 < coordinates; ++pivot) {
            unsigned later =
                next() & ((1u << coordinates) - (1u << (pivot + 1)));
            unsigned mask = (1u << pivot) | later;
            masks.push_back(
                mask
                | (unsigned(gf2_test::evaluate(mask, false, base))
                   << coordinates));
        }
        return masks;
    };
    auto signature = makeSignature(2, 3);
    auto nextSignature = makeSignature(3, 3);
    for (unsigned sample = 0; sample < 32; ++sample) {
        CAPTURE(sample);
        auto leftMasks = equations(5);
        auto rightMasks = equations(5);
        auto nextMasks = equations(6);
        if (sample % 7 == 0) leftMasks.push_back(1u << 5);
        auto leftPoints = gf2_test::solutions(leftMasks, 5);
        auto rightPoints = gf2_test::solutions(rightMasks, 5);
        auto nextPoints = gf2_test::solutions(nextMasks, 6);
        auto left = fromMasks(signature, leftMasks);
        auto right = fromMasks(signature, rightMasks);
        auto nextRelation = fromMasks(nextSignature, nextMasks);
        auto checkPoints = [](const GF2AffineRelation &relation,
                              const gf2_test::Points &points) {
            for (unsigned point = 0;
                 point < (1u << relation.getSignature().getNumCoordinates());
                 ++point)
                CHECK(containsMask(relation, point) == points.contains(point));
        };
        checkPoints(left, leftPoints);
        checkPoints(
            takeValue(left.intersect(right)),
            gf2_test::intersect(leftPoints, rightPoints));
        checkPoints(
            takeValue(left.join(right)),
            gf2_test::hull(leftPoints, rightPoints));
        checkPoints(
            takeValue(left.project({1, 0}, {2, 0})),
            gf2_test::project(leftPoints, 2, 3, {1, 0}, {2, 0}));
        checkPoints(
            takeValue(left.compose(nextRelation, signature)),
            gf2_test::compose(leftPoints, nextPoints, 2, 3, 3));
        auto generators = left.toGenerators();
        CHECK(generatedPoints(generators) == leftPoints);
        CHECK(GF2AffineRelation::fromGenerators(generators) == left);
        std::reverse(leftMasks.begin(), leftMasks.end());
        if (!leftMasks.empty()) leftMasks.push_back(leftMasks.front());
        CHECK(fromMasks(signature, leftMasks) == left);
        if (!left.isBottom()) {
            llvm::SmallVector<Vector> directions(generators.getDirections());
            std::reverse(directions.begin(), directions.end());
            directions.push_back(Vector(5));
            CHECK(
                GF2AffineRelation::fromGenerators(takeValue(
                    AffineGeneratorForm::create(
                        signature,
                        *generators.getBasePoint(),
                        directions)))
                == left);
        }
        for (unsigned predicate = 0; predicate < 64; ++predicate) {
            auto expression = equation(signature, predicate);
            auto values = gf2_test::predicateValues(predicate, 5, leftPoints);
            CHECK(
                takeValue(left.proveZero(expression))
                == (leftPoints.empty() ? PredicateProof::Unreachable
                    : values.empty()   ? PredicateProof::Proven
                                       : PredicateProof::NotProven));
            auto normal = takeValue(left.normalize(expression));
            if (!normal) continue;
            CHECK(takeValue(left.normalize(*normal)) == normal);
            for (unsigned point : leftPoints)
                CHECK(
                    evaluateExpression(*normal, point)
                    == values.contains(point));
        }
        auto callerSignature = makeSignature(1, 1);
        llvm::SmallVector<unsigned> callerMasks{sample & 7u};
        auto caller = fromMasks(callerSignature, callerMasks);
        llvm::SmallVector<unsigned> incomingMasks{next() & 7u, next() & 7u};
        auto applied = takeValue(left.apply(
            {equation(callerSignature, incomingMasks[0]),
             equation(callerSignature, incomingMasks[1])},
            caller,
            signature));
        checkApplication(
            applied,
            gf2_test::apply(
                gf2_test::solutions(callerMasks, 2),
                leftPoints,
                2,
                3,
                incomingMasks));
    }
}

//===- GF2AffineRelationTest.cpp - Affine relation tests
//--------------------===//

#include "quantum-mlir/Dialect/Quantum/Analysis/affine/GF2AffineRelation.h"

#include <doctest/doctest.h>
#include <llvm/ADT/SmallVector.h>
#include <map>
#include <utility>

namespace {

using mlir::quantum::gf2::AffineExpr;
using mlir::quantum::gf2::GF2AffineRelation;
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
    REQUIRE(signature.getNumCoordinates() <= 4);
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
    REQUIRE(signature.getNumCoordinates() <= 4);
    llvm::SmallVector<bool> inputs;
    llvm::SmallVector<bool> outputs;
    for (size_t i = 0; i < signature.getNumInputs(); ++i)
        inputs.push_back((assignment >> i) & 1);
    for (size_t i = 0; i < signature.getNumOutputs(); ++i)
        outputs.push_back((assignment >> (signature.getNumInputs() + i)) & 1);
    return takeValue(relation.contains(inputs, outputs));
}

// Direct equation evaluation provides an oracle independent of elimination.
bool satisfies(
    llvm::ArrayRef<unsigned> masks,
    size_t coordinates,
    unsigned assignment)
{
    for (unsigned mask : masks) {
        bool value = (mask >> coordinates) & 1;
        for (size_t bit = 0; bit < coordinates; ++bit)
            value ^= ((mask >> bit) & 1) && ((assignment >> bit) & 1);
        if (value) return false;
    }
    return true;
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

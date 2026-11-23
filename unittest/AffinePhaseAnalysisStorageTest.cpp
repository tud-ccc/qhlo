//===- AffinePhaseAnalysisStorageTest.cpp - Shared expression tests
//--------===//

#include "quantum-mlir/Dialect/Quantum/Analysis/AffinePhaseAnalysisStorage.h"

#include "quantum-mlir/Dialect/Quantum/Analysis/affine/GF2AffineRelation.h"

#include <doctest/doctest.h>
#include <memory>
#include <type_traits>
#include <utility>
#include <vector>

namespace {

using mlir::quantum::AffineExprRef;
using mlir::quantum::AffinePhaseAnalysisStorage;
using mlir::quantum::gf2::AffineExpr;
using mlir::quantum::gf2::GF2AffineRelation;
using mlir::quantum::gf2::PredicateProof;
using mlir::quantum::gf2::RelationSignature;
using mlir::quantum::gf2::SymbolEnvironment;
using mlir::quantum::gf2::Vector;

static_assert(std::is_const_v<AffineExprRef::element_type>);
static_assert(!std::is_copy_constructible_v<AffinePhaseAnalysisStorage>);
static_assert(!std::is_move_constructible_v<AffinePhaseAnalysisStorage>);

template<typename T>
T takeValue(llvm::FailureOr<T> result)
{
    REQUIRE(llvm::succeeded(result));
    return std::move(*result);
}

SymbolEnvironment makeEnvironment(size_t count)
{
    SymbolEnvironment environment;
    for (size_t i = 0; i < count; ++i) CHECK(environment.addSymbol() == i);
    return environment;
}

} // namespace

TEST_CASE("Affine phase storage shares structural values and counts requests")
{
    AffinePhaseAnalysisStorage storage;
    auto initial = storage.getStatistics();
    CHECK(initial.internRequests == 0);
    CHECK(initial.internHits == 0);
    CHECK(initial.uniqueExpressions == 0);
    auto environment = makeEnvironment(1);
    auto zero = storage.intern(AffineExpr::zero(environment));
    auto one = storage.intern(AffineExpr::one(environment));
    auto x = storage.intern(takeValue(AffineExpr::variable(environment, 0)));
    auto complement = storage.intern(takeValue(x->xorWith(*one)));
    CHECK(zero != one);
    CHECK(x != complement);
    CHECK(storage.intern(*x) == x);
    CHECK(storage.intern(takeValue(x->xorWith(*x))) == zero);
    CHECK(storage.intern(takeValue(complement->xorWith(*one))) == x);
    auto statistics = storage.getStatistics();
    CHECK(statistics.internRequests == 7);
    CHECK(statistics.internHits == 3);
    CHECK(statistics.uniqueExpressions == 4);
}

TEST_CASE("Affine phase storage distinguishes scopes and independent owners")
{
    AffinePhaseAnalysisStorage first;
    AffinePhaseAnalysisStorage second;
    auto environment = makeEnvironment(1);
    auto alias = environment;
    auto unrelated = makeEnvironment(1);
    auto value = takeValue(AffineExpr::variable(environment, 0));
    auto reference = first.intern(value);
    CHECK(first.intern(takeValue(AffineExpr::variable(alias, 0))) == reference);
    auto foreign = first.intern(takeValue(AffineExpr::variable(unrelated, 0)));
    CHECK(foreign != reference);
    CHECK_FALSE(*foreign == *reference);
    CHECK(
        first.intern(AffineExpr::zero(environment))
        != first.intern(AffineExpr::zero(unrelated)));
    auto otherOwner = second.intern(*reference);
    CHECK(otherOwner != reference);
    CHECK(*otherOwner == *reference);
    CHECK(second.intern(value) == otherOwner);
    CHECK(first.getStatistics().uniqueExpressions == 4);
    CHECK(second.getStatistics().uniqueExpressions == 1);
}

TEST_CASE(
    "Affine phase storage keys survive environment extension and trailing "
    "zeros")
{
    AffinePhaseAnalysisStorage storage;
    auto environment = makeEnvironment(1);
    auto value = takeValue(AffineExpr::variable(environment, 0));
    auto reference = storage.intern(value);
    auto zero = storage.intern(AffineExpr::zero(environment));
    auto scopeHash = hash_value(environment);
    for (size_t i = 1; i < 130; ++i) CHECK(environment.addSymbol() == i);
    CHECK(hash_value(environment) == scopeHash);
    CHECK(storage.intern(value) == reference);
    Vector padded(130);
    REQUIRE(llvm::succeeded(padded.setBit(0)));
    CHECK(
        storage.intern(
            takeValue(AffineExpr::fromCoefficients(environment, padded)))
        == reference);
    CHECK(
        storage.intern(
            takeValue(AffineExpr::fromCoefficients(environment, Vector(130))))
        == zero);
    CHECK_FALSE(takeValue(reference->getCoefficient(129)));
    for (size_t bit :
         {size_t(62), size_t(63), size_t(64), size_t(128), size_t(129)}) {
        auto high = takeValue(AffineExpr::variable(environment, bit));
        auto interned = storage.intern(high);
        CHECK(interned != reference);
        CHECK(storage.intern(high) == interned);
        CHECK(takeValue(interned->getCoefficient(bit)));
    }
    CHECK(storage.getStatistics().uniqueExpressions == 7);
}

TEST_CASE(
    "Affine phase storage keeps immutable addresses stable through table "
    "growth")
{
    AffinePhaseAnalysisStorage storage;
    auto environment = makeEnvironment(8);
    auto zero = storage.intern(AffineExpr::zero(environment));
    auto address = zero.get();
    std::vector<AffineExprRef> references;
    // Enumerate keys over eight coordinates, not concrete quantum states.
    for (unsigned mask = 0; mask < 512; ++mask) {
        Vector coefficients(8);
        for (size_t bit = 0; bit < 8; ++bit)
            REQUIRE(
                llvm::succeeded(coefficients.setBit(bit, (mask >> bit) & 1)));
        references.push_back(storage.intern(takeValue(
            AffineExpr::fromCoefficients(
                environment,
                std::move(coefficients),
                (mask >> 8) & 1))));
    }
    CHECK(zero.get() == address);
    CHECK(references[0] == zero);
    for (const auto &reference : references)
        CHECK(storage.intern(*reference) == reference);
    auto statistics = storage.getStatistics();
    CHECK(statistics.uniqueExpressions == 512);
    CHECK(statistics.internRequests == 1025);
    CHECK(statistics.internHits == 513);
}

TEST_CASE(
    "Affine phase storage never interns contextual equalities permanently")
{
    AffinePhaseAnalysisStorage storage;
    auto environment = makeEnvironment(2);
    auto signature =
        takeValue(RelationSignature::create(environment, {0}, {1}));
    auto x = storage.intern(takeValue(AffineExpr::variable(environment, 0)));
    auto y = storage.intern(takeValue(AffineExpr::variable(environment, 1)));
    auto identity = takeValue(GF2AffineRelation::identity(signature));
    CHECK(takeValue(identity.proveEqual(*x, *y)) == PredicateProof::Proven);
    CHECK(x != y);
    CHECK(storage.intern(*x) == x);
    CHECK(storage.intern(*y) == y);
    auto grown = takeValue(identity.join(GF2AffineRelation::top(signature)));
    CHECK(takeValue(grown.proveEqual(*x, *y)) == PredicateProof::NotProven);
    CHECK(x != y);
    CHECK(storage.getStatistics().uniqueExpressions == 2);
}

TEST_CASE(
    "Affine phase storage destroys unretained values and retained handles "
    "remain valid")
{
    std::weak_ptr<const AffineExpr> dropped;
    std::weak_ptr<const AffineExpr> retained;
    AffineExprRef external;
    {
        AffinePhaseAnalysisStorage storage;
        {
            auto environment = makeEnvironment(65);
            dropped = storage.intern(AffineExpr::zero(environment));
            external = storage.intern(
                takeValue(AffineExpr::variable(environment, 64)));
            retained = external;
        }
        // The original environment and temporary handles are gone. The owner
        // still retains both values, and each value retains its environment.
        CHECK_FALSE(dropped.expired());
        CHECK_FALSE(retained.expired());
        CHECK(external->getEnvironment().getNumSymbols() == 65);
    }
    // Weak references observe actual object destruction, not just table size.
    CHECK(dropped.expired());
    CHECK_FALSE(retained.expired());
    CHECK(takeValue(external->getCoefficient(64)));
    CHECK(external->getEnvironment().getNumSymbols() == 65);
    external.reset();
    CHECK(retained.expired());
}

//===- AffineExprTest.cpp - Symbolic expression tests
//-----------------------===//

#include "quantum-mlir/Dialect/Quantum/Analysis/affine/AffineExpr.h"

#include <cstdint>
#include <doctest/doctest.h>
#include <llvm/ADT/SmallVector.h>
#include <utility>

namespace {

using mlir::quantum::gf2::AffineExpr;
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

AffineExpr
fromMask(const SymbolEnvironment &environment, unsigned mask, bool constant)
{
    REQUIRE(environment.getNumSymbols() <= 4);
    Vector coefficients(environment.getNumSymbols());
    for (size_t i = 0; i < environment.getNumSymbols(); ++i)
        REQUIRE(llvm::succeeded(coefficients.setBit(i, (mask >> i) & 1)));
    return takeValue(
        AffineExpr::fromCoefficients(
            environment,
            std::move(coefficients),
            constant));
}

bool evaluate(const AffineExpr &expression, llvm::ArrayRef<bool> assignment)
{
    REQUIRE(assignment.size() == expression.getEnvironment().getNumSymbols());
    bool value = expression.getConstant();
    for (size_t i = 0; i < assignment.size(); ++i)
        if (takeValue(expression.getCoefficient(i))) value ^= assignment[i];
    return value;
}

bool evaluateMask(const AffineExpr &expression, uint64_t mask)
{
    REQUIRE(expression.getEnvironment().getNumSymbols() <= 64);
    llvm::SmallVector<bool> assignment;
    for (size_t i = 0; i < expression.getEnvironment().getNumSymbols(); ++i)
        assignment.push_back((mask >> i) & 1);
    return evaluate(expression, assignment);
}

// The scalar oracle evaluates the original mask, independently of expression
// XOR, substitution, or coordinate translation.
bool evaluateScalar(unsigned coefficients, bool constant, unsigned assignment)
{
    unsigned bits = coefficients & assignment;
    while (bits) {
        constant ^= bits & 1;
        bits >>= 1;
    }
    return constant;
}

} // namespace

TEST_CASE("GF2 affine expressions distinguish constants and invalid symbols")
{
    SymbolEnvironment environment;
    AffineExpr zero = AffineExpr::zero(environment);
    AffineExpr one = AffineExpr::one(environment);
    CHECK_FALSE(zero.getConstant());
    CHECK(one.getConstant());
    CHECK_FALSE(zero == one);
    CHECK_FALSE(evaluateMask(zero, 0));
    CHECK(evaluateMask(one, 0));
    CHECK(takeValue(zero.xorWith(one)) == one);
    CHECK(takeValue(one.xorWith(one)) == zero);
    CHECK(llvm::failed(AffineExpr::variable(environment, 0)));
    CHECK(llvm::failed(zero.getCoefficient(0)));
    CHECK(llvm::failed(AffineExpr::fromCoefficients(environment, Vector(1))));
    CHECK(
        takeValue(AffineExpr::fromCoefficients(environment, Vector())) == zero);

    size_t symbol = environment.addSymbol();
    AffineExpr variable = takeValue(AffineExpr::variable(environment, symbol));
    CHECK(takeValue(variable.getCoefficient(symbol)));
    CHECK_FALSE(variable.getConstant());
    CHECK_FALSE(takeValue(zero.getCoefficient(symbol)));
    CHECK(llvm::failed(AffineExpr::variable(environment, symbol + 1)));
}

TEST_CASE("GF2 affine environments share scope only through explicit copies")
{
    SymbolEnvironment first = makeEnvironment(2);
    SymbolEnvironment second = makeEnvironment(2);
    SymbolEnvironment alias = first;
    CHECK(first == alias);
    CHECK_FALSE(first == second);
    CHECK(alias.addSymbol() == 2);
    CHECK(first.getNumSymbols() == 3);
    CHECK(second.getNumSymbols() == 2);
    CHECK(first.addSymbol() == 3);
    CHECK(alias.getNumSymbols() == 4);

    AffineExpr lhs = takeValue(AffineExpr::variable(first, 0));
    AffineExpr same = takeValue(AffineExpr::variable(alias, 0));
    AffineExpr unrelated = takeValue(AffineExpr::variable(second, 0));
    CHECK(lhs == same);
    CHECK_FALSE(lhs == unrelated);
    CHECK(llvm::failed(lhs.xorWith(unrelated)));
    CHECK(
        llvm::failed(
            AffineExpr::zero(first).xorWith(AffineExpr::zero(second))));
    CHECK(
        llvm::failed(AffineExpr::one(first).xorWith(AffineExpr::one(second))));
    CHECK(takeValue(lhs.xorWith(same)) == AffineExpr::zero(first));

    AffineExpr retained = [] {
        SymbolEnvironment local = makeEnvironment(1);
        return takeValue(AffineExpr::variable(local, 0));
    }();
    CHECK(retained.getEnvironment().getNumSymbols() == 1);
    CHECK(evaluateMask(retained, 1));
}

TEST_CASE("GF2 affine expressions retain meaning after append-only extension")
{
    SymbolEnvironment environment = makeEnvironment(1);
    Vector originalCoefficients(1);
    REQUIRE(llvm::succeeded(originalCoefficients.setBit(0)));
    AffineExpr original = takeValue(
        AffineExpr::fromCoefficients(environment, originalCoefficients, true));
    AffineExpr retainedCopy = original;
    REQUIRE(llvm::succeeded(originalCoefficients.setBit(0, false)));
    CHECK(takeValue(original.getCoefficient(0)));

    for (size_t i = 1; i < 129; ++i) CHECK(environment.addSymbol() == i);
    Vector padded(129);
    REQUIRE(llvm::succeeded(padded.setBit(0)));
    AffineExpr recreated =
        takeValue(AffineExpr::fromCoefficients(environment, padded, true));
    CHECK(original == retainedCopy);
    CHECK(original == recreated);
    for (size_t i = 1; i < 129; ++i)
        CHECK_FALSE(takeValue(original.getCoefficient(i)));
    CHECK(
        takeValue(original.xorWith(recreated))
        == AffineExpr::zero(environment));

    llvm::SmallVector<bool> assignment(129, true);
    CHECK_FALSE(evaluate(original, assignment));
    assignment[0] = false;
    CHECK(evaluate(original, assignment));
    AffineExpr high = takeValue(AffineExpr::variable(environment, 128));
    AffineExpr sum = takeValue(original.xorWith(high));
    CHECK_FALSE(evaluate(sum, assignment));
    CHECK(takeValue(sum.xorWith(high)) == original);
    CHECK(original == retainedCopy);
    CHECK(llvm::failed(original.getCoefficient(129)));
}

TEST_CASE("GF2 affine XOR matches scalar evaluation for all four-symbol forms")
{
    SymbolEnvironment environment = makeEnvironment(4);
    for (unsigned left = 0; left < 32; ++left) {
        AffineExpr lhs = fromMask(environment, left & 15, left & 16);
        AffineExpr snapshot = lhs;
        CHECK(takeValue(lhs.xorWith(lhs)) == AffineExpr::zero(environment));
        AffineExpr complement =
            takeValue(lhs.xorWith(AffineExpr::one(environment)));
        CHECK(
            takeValue(complement.xorWith(AffineExpr::one(environment))) == lhs);
        for (unsigned right = 0; right < 32; ++right) {
            AffineExpr rhs = fromMask(environment, right & 15, right & 16);
            AffineExpr sum = takeValue(lhs.xorWith(rhs));
            CHECK(sum == takeValue(rhs.xorWith(lhs)));
            for (unsigned assignment = 0; assignment < 16; ++assignment) {
                CHECK(
                    evaluateMask(sum, assignment)
                    == (evaluateScalar(left & 15, left & 16, assignment)
                        != evaluateScalar(right & 15, right & 16, assignment)));
                CHECK(
                    evaluateMask(complement, assignment)
                    != evaluateScalar(left & 15, left & 16, assignment));
            }
        }
        CHECK(lhs == snapshot);
    }
}

TEST_CASE("GF2 affine translation preserves tuple symbols and round-trips")
{
    SymbolEnvironment source = makeEnvironment(3);
    SymbolEnvironment target = makeEnvironment(3);
    llvm::SmallVector<size_t> mapping{2, 0, 1};
    llvm::SmallVector<size_t> inverse{1, 2, 0};
    for (unsigned form = 0; form < 16; ++form) {
        AffineExpr expression = fromMask(source, form & 7, form & 8);
        AffineExpr translated =
            takeValue(expression.translate(target, mapping));
        CHECK(takeValue(translated.translate(source, inverse)) == expression);
        CHECK_FALSE(translated == expression);
        CHECK(
            takeValue(expression.translate(source, mapping))
            == takeValue(expression.substitute(
                source,
                {takeValue(AffineExpr::variable(source, 2)),
                 takeValue(AffineExpr::variable(source, 0)),
                 takeValue(AffineExpr::variable(source, 1))})));
        for (unsigned assignment = 0; assignment < 8; ++assignment) {
            unsigned sourceAssignment = 0;
            for (size_t i = 0; i < mapping.size(); ++i)
                sourceAssignment |= ((assignment >> mapping[i]) & 1) << i;
            CHECK(
                evaluateMask(translated, assignment)
                == evaluateScalar(form & 7, form & 8, sourceAssignment));
        }
    }

    AffineExpr a = takeValue(AffineExpr::variable(source, 0));
    AffineExpr b = takeValue(AffineExpr::variable(source, 1));
    AffineExpr parity = takeValue(a.xorWith(b));
    AffineExpr ta = takeValue(a.translate(target, mapping));
    AffineExpr tb = takeValue(b.translate(target, mapping));
    AffineExpr tp = takeValue(parity.translate(target, mapping));
    CHECK(takeValue(ta.xorWith(tb)) == tp);

    CHECK(source.addSymbol() == 3);
    CHECK(target.addSymbol() == 3);
    CHECK(takeValue(a.translate(target, mapping)) == ta);
    CHECK(takeValue(tp.translate(source, inverse)) == parity);
    CHECK(
        llvm::failed(takeValue(AffineExpr::variable(source, 3))
                         .translate(target, mapping)));
    CHECK(
        takeValue(AffineExpr::one(source).translate(target, {}))
        == AffineExpr::one(target));
}

TEST_CASE("GF2 affine substitution matches all small scalar compositions")
{
    SymbolEnvironment source = makeEnvironment(3);
    SymbolEnvironment target = makeEnvironment(2);
    for (unsigned images = 0; images < 512; ++images) {
        llvm::SmallVector<AffineExpr> replacements;
        for (size_t i = 0; i < 3; ++i) {
            unsigned image = (images >> (3 * i)) & 7;
            replacements.push_back(fromMask(target, image & 3, image & 4));
        }
        for (unsigned form = 0; form < 16; ++form) {
            AffineExpr expression = fromMask(source, form & 7, form & 8);
            AffineExpr substituted =
                takeValue(expression.substitute(target, replacements));
            for (unsigned assignment = 0; assignment < 4; ++assignment) {
                unsigned sourceAssignment = 0;
                for (size_t i = 0; i < 3; ++i) {
                    unsigned image = (images >> (3 * i)) & 7;
                    sourceAssignment |=
                        unsigned(
                            evaluateScalar(image & 3, image & 4, assignment))
                        << i;
                }
                CHECK(
                    evaluateMask(substituted, assignment)
                    == evaluateScalar(form & 7, form & 8, sourceAssignment));
            }
        }
    }

    AffineExpr parity = fromMask(source, 3, false);
    AffineExpr x = takeValue(AffineExpr::variable(target, 0));
    CHECK(
        takeValue(parity.substitute(target, {x, x}))
        == AffineExpr::zero(target));
    CHECK(
        takeValue(parity.substitute(target, {x, AffineExpr::one(target)}))
        == takeValue(x.xorWith(AffineExpr::one(target))));
    CHECK(
        takeValue(AffineExpr::one(source).substitute(target, {}))
        == AffineExpr::one(target));
    CHECK(source.addSymbol() == 3);
    CHECK(
        takeValue(parity.substitute(target, {x, x}))
        == AffineExpr::zero(target));
}

TEST_CASE("GF2 affine invalid mappings fail without changing expressions")
{
    SymbolEnvironment source = makeEnvironment(2);
    SymbolEnvironment target = makeEnvironment(3);
    SymbolEnvironment unrelated = makeEnvironment(3);
    AffineExpr expression = fromMask(source, 3, true);
    AffineExpr snapshot = expression;
    CHECK(llvm::failed(expression.translate(target, {})));
    CHECK(llvm::failed(expression.translate(target, {0})));
    CHECK(llvm::failed(expression.translate(target, {0, 0})));
    CHECK(llvm::failed(expression.translate(target, {0, 3})));
    CHECK(llvm::failed(expression.translate(target, {0, 1, 2})));

    AffineExpr x = takeValue(AffineExpr::variable(target, 0));
    AffineExpr other = takeValue(AffineExpr::variable(unrelated, 0));
    CHECK(llvm::failed(expression.substitute(target, {})));
    CHECK(llvm::failed(expression.substitute(target, {x})));
    CHECK(llvm::failed(expression.substitute(target, {x, other})));
    CHECK(llvm::failed(expression.substitute(target, {x, x, x})));
    CHECK(expression == snapshot);
    CHECK(source.getNumSymbols() == 2);
    CHECK(target.getNumSymbols() == 3);
}

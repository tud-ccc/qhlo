//===- GF2TestOracle.h - Independent bounded finite-set oracle ---*- C++
//-*-===//

#ifndef QUANTUM_MLIR_UNITTEST_GF2TESTORACLE_H
#define QUANTUM_MLIR_UNITTEST_GF2TESTORACLE_H

#include <algorithm>
#include <cstddef>
#include <doctest/doctest.h>
#include <iterator>
#include <llvm/ADT/ArrayRef.h>
#include <set>
#include <vector>

// Only scalar masks and concrete points belong here. In particular this oracle
// must not include kernel headers or call elimination, conversion, or queries.
namespace gf2_test {

using Points = std::set<unsigned>;
constexpr size_t maxCoordinates = 8;

inline void checkBudget(llvm::ArrayRef<size_t> dimensions)
{
    size_t total = 0;
    for (size_t dimension : dimensions) total += dimension;
    REQUIRE(total <= maxCoordinates);
}

inline bool evaluate(unsigned coefficients, bool constant, unsigned point)
{
    unsigned bits = coefficients & point;
    while (bits) {
        constant ^= bits & 1;
        bits >>= 1;
    }
    return constant;
}

inline bool satisfies(
    llvm::ArrayRef<unsigned> equations,
    size_t coordinates,
    unsigned point)
{
    checkBudget({coordinates});
    for (unsigned equation : equations)
        if (evaluate(
                equation & ((1u << coordinates) - 1),
                (equation >> coordinates) & 1,
                point))
            return false;
    return true;
}

inline Points solutions(llvm::ArrayRef<unsigned> equations, size_t coordinates)
{
    checkBudget({coordinates});
    Points points;
    for (unsigned point = 0; point < (1u << coordinates); ++point)
        if (satisfies(equations, coordinates, point)) points.insert(point);
    return points;
}

inline Points intersect(const Points &left, const Points &right)
{
    Points result;
    std::set_intersection(
        left.begin(),
        left.end(),
        right.begin(),
        right.end(),
        std::inserter(result, result.end()));
    return result;
}

inline Points hull(Points points, const Points &other)
{
    points.insert(other.begin(), other.end());
    if (points.empty()) return {};
    unsigned base = *points.begin();
    Points span{0};
    for (unsigned point : points) {
        std::vector<unsigned> previous(span.begin(), span.end());
        for (unsigned direction : previous)
            span.insert(direction ^ point ^ base);
    }
    Points result;
    for (unsigned direction : span) result.insert(base ^ direction);
    return result;
}

inline Points project(
    const Points &points,
    size_t inputs,
    size_t outputs,
    llvm::ArrayRef<size_t> inputSlots,
    llvm::ArrayRef<size_t> outputSlots)
{
    checkBudget({inputs, outputs});
    Points result;
    for (unsigned point : points) {
        unsigned projected = 0;
        for (size_t i = 0; i < inputSlots.size(); ++i) {
            REQUIRE(inputSlots[i] < inputs);
            projected |= ((point >> inputSlots[i]) & 1) << i;
        }
        for (size_t i = 0; i < outputSlots.size(); ++i) {
            REQUIRE(outputSlots[i] < outputs);
            projected |= ((point >> (inputs + outputSlots[i])) & 1)
                         << (inputSlots.size() + i);
        }
        result.insert(projected);
    }
    return result;
}

inline Points compose(
    const Points &left,
    const Points &right,
    size_t inputs,
    size_t intermediate,
    size_t outputs)
{
    checkBudget({inputs, intermediate, outputs});
    Points result;
    for (unsigned first : left)
        for (unsigned second : right)
            if ((first >> inputs) == (second & ((1u << intermediate) - 1)))
                result.insert(
                    (first & ((1u << inputs) - 1))
                    | ((second >> intermediate) << inputs));
    return result;
}

inline Points parameterize(
    size_t coordinates,
    unsigned base,
    llvm::ArrayRef<unsigned> directions)
{
    checkBudget({coordinates, directions.size()});
    Points result;
    for (unsigned parameters = 0; parameters < (1u << directions.size());
         ++parameters) {
        unsigned point = base;
        for (size_t i = 0; i < directions.size(); ++i)
            if ((parameters >> i) & 1) point ^= directions[i];
        result.insert(point);
    }
    return result;
}

// A predicate's truth set is a canonical semantic key in a fixed context.
// This deliberately does not predict the production RREF representative.
inline Points
predicateValues(unsigned predicate, size_t coordinates, const Points &context)
{
    checkBudget({coordinates});
    Points result;
    for (unsigned point : context)
        if (!satisfies({predicate}, coordinates, point)) result.insert(point);
    return result;
}

inline Points apply(
    const Points &caller,
    const Points &relation,
    size_t callerCoordinates,
    size_t outputs,
    llvm::ArrayRef<unsigned> incoming)
{
    checkBudget({callerCoordinates, incoming.size(), outputs});
    Points result;
    for (unsigned point : caller) {
        unsigned inputs = 0;
        for (size_t i = 0; i < incoming.size(); ++i)
            inputs |=
                unsigned(!satisfies({incoming[i]}, callerCoordinates, point))
                << i;
        for (unsigned transition : relation)
            if ((transition & ((1u << incoming.size()) - 1)) == inputs)
                result.insert(
                    point
                    | ((transition >> incoming.size()) << callerCoordinates));
    }
    return result;
}

} // namespace gf2_test

#endif // QUANTUM_MLIR_UNITTEST_GF2TESTORACLE_H

//===- GF2BackendTest.cpp - Binary linear algebra tests
//---------------------===//

#include "quantum-mlir/Dialect/Quantum/Analysis/affine/GF2Backend.h"

#include <doctest/doctest.h>
#include <initializer_list>
#include <set>
#include <utility>
#include <vector>

namespace {

using mlir::quantum::gf2::Matrix;
using mlir::quantum::gf2::Vector;

template<typename T>
T takeValue(llvm::FailureOr<T> result)
{
    REQUIRE(llvm::succeeded(result));
    return std::move(*result);
}

void checkSuccess(llvm::LogicalResult result)
{ CHECK(llvm::succeeded(result)); }

void checkFailure(llvm::LogicalResult result) { CHECK(llvm::failed(result)); }

Matrix makeMatrix(size_t columns, std::initializer_list<unsigned> masks)
{
    Matrix matrix(masks.size(), columns);
    size_t row = 0;
    for (unsigned mask : masks) {
        for (size_t column = 0; column < columns; ++column)
            checkSuccess(matrix.setBit(row, column, (mask >> column) & 1));
        ++row;
    }
    return matrix;
}

// The oracle uses scalar assignment evaluation, not backend row reduction.
bool satisfies(llvm::ArrayRef<unsigned> masks, unsigned assignment)
{
    for (unsigned mask : masks) {
        unsigned value = mask & assignment;
        bool parity = false;
        while (value) {
            parity ^= value & 1;
            value >>= 1;
        }
        if (parity) return false;
    }
    return true;
}

std::vector<unsigned> getMasks(const Matrix &matrix)
{
    std::vector<unsigned> masks(matrix.getNumRows(), 0);
    for (size_t row = 0; row < matrix.getNumRows(); ++row)
        for (size_t column = 0; column < matrix.getNumColumns(); ++column)
            if (takeValue(matrix.getBit(row, column)))
                masks[row] |= 1u << column;
    return masks;
}

void checkReduced(const Matrix &matrix, llvm::ArrayRef<size_t> pivots)
{
    for (size_t row = 0; row < pivots.size(); ++row) {
        if (row) CHECK(pivots[row - 1] < pivots[row]);
        for (size_t column = 0; column < pivots[row]; ++column)
            CHECK_FALSE(takeValue(matrix.getBit(row, column)));
        for (size_t other = 0; other < matrix.getNumRows(); ++other)
            CHECK(
                takeValue(matrix.getBit(other, pivots[row])) == (other == row));
    }
}

} // namespace

TEST_CASE("GF2 backend vectors preserve packed word boundaries")
{
    for (size_t width : {0u, 1u, 63u, 64u, 65u, 129u}) {
        CAPTURE(width);
        Vector vector(width);
        CHECK(vector.getSize() == width);
        for (size_t bit = 0; bit < width; ++bit)
            CHECK_FALSE(takeValue(vector.getBit(bit)));
        for (size_t bit = 0; bit < width; ++bit)
            checkSuccess(vector.setBit(bit, bit % 3 == 0));
        Vector copy = vector;
        if (width) {
            checkSuccess(copy.setBit(width - 1));
            checkSuccess(copy.setBit(width - 1, false));
            CHECK_FALSE(takeValue(copy.getBit(width - 1)));
        }
        for (size_t bit = 0; bit < width; ++bit)
            CHECK(takeValue(vector.getBit(bit)) == (bit % 3 == 0));

        Vector other(width);
        for (size_t bit = 0; bit < width; ++bit)
            checkSuccess(other.setBit(bit, bit % 2 == 0));
        Vector sum = vector;
        checkSuccess(sum.xorWith(other));
        for (size_t bit = 0; bit < width; ++bit)
            CHECK(
                takeValue(sum.getBit(bit))
                == ((bit % 3 == 0) != (bit % 2 == 0)));
        checkSuccess(sum.xorWith(other));
        CHECK(sum == vector);
        checkSuccess(sum.xorWith(sum));
        CHECK(sum == Vector(width));
    }
    CHECK_FALSE(Vector(63) == Vector(64));
}

TEST_CASE("GF2 backend preserves empty matrix dimensions")
{
    for (size_t rowCount : {0u, 3u}) {
        for (size_t columnCount : {0u, 65u}) {
            Matrix matrix(rowCount, columnCount);
            CHECK(matrix.getNumRows() == rowCount);
            CHECK(matrix.getNumColumns() == columnCount);
            CHECK(matrix.rref().empty());
            CHECK(matrix == Matrix(rowCount, columnCount));
            CHECK(takeValue(matrix.rref(0)).empty());
            if (rowCount)
                CHECK(takeValue(matrix.getRow(0)) == Vector(columnCount));
        }
    }
    Matrix empty = takeValue(Matrix::fromRows({}, 129));
    CHECK(empty.getNumRows() == 0);
    CHECK(empty.getNumColumns() == 129);
    CHECK_FALSE(Matrix(0, 0) == Matrix(0, 1));
    CHECK_FALSE(Matrix(0, 0) == Matrix(1, 0));
    std::vector<Vector> rows(3, Vector(0));
    CHECK(takeValue(Matrix::fromRows(rows, 0)) == Matrix(3, 0));
}

TEST_CASE("GF2 backend matrix row operations have value semantics")
{
    Matrix matrix = makeMatrix(4, {0b0101, 0b1010, 0b1111});
    Matrix original = matrix;
    checkSuccess(matrix.swapRows(0, 1));
    CHECK(matrix == makeMatrix(4, {0b1010, 0b0101, 0b1111}));
    checkSuccess(matrix.xorRows(2, 1));
    CHECK(takeValue(matrix.getRow(2)) == takeValue(matrix.getRow(0)));
    Vector rowCopy = takeValue(matrix.getRow(0));
    checkSuccess(rowCopy.setBit(0));
    CHECK_FALSE(takeValue(matrix.getBit(0, 0)));
    checkSuccess(matrix.setRow(0, rowCopy));
    CHECK(takeValue(matrix.getBit(0, 0)));
    checkSuccess(matrix.swapRows(0, 0));
    checkSuccess(matrix.xorRows(2, 2));
    CHECK(takeValue(matrix.getRow(2)) == Vector(4));
    CHECK(original == makeMatrix(4, {0b0101, 0b1010, 0b1111}));
    Matrix sum = original;
    checkSuccess(sum.xorWith(matrix));
    checkSuccess(sum.xorWith(matrix));
    CHECK(sum == original);
    checkSuccess(sum.xorWith(sum));
    CHECK(sum == Matrix(3, 4));

    Vector value = takeValue(original.getRow(0));
    Vector moved(std::move(value));
    CHECK(value.getSize() == 0);
    checkFailure(value.getBit(0));
    CHECK(moved == takeValue(original.getRow(0)));
    value = std::move(moved);
    CHECK(moved.getSize() == 0);
    CHECK(value == takeValue(original.getRow(0)));
}

TEST_CASE("GF2 backend invalid operations return failure without mutation")
{
    Vector vector(65);
    checkSuccess(vector.setBit(64));
    Vector originalVector = vector;
    checkFailure(vector.getBit(65));
    checkFailure(vector.setBit(65));
    checkFailure(vector.xorWith(Vector(64)));
    CHECK(vector == originalVector);
    checkFailure(Vector().getBit(0));

    Matrix matrix = makeMatrix(3, {0b101, 0b010});
    Matrix original = matrix;
    checkFailure(matrix.getBit(2, 0));
    checkFailure(matrix.getBit(0, 3));
    checkFailure(matrix.setBit(2, 0));
    checkFailure(matrix.setBit(0, 3));
    checkFailure(matrix.getRow(2));
    checkFailure(matrix.setRow(2, Vector(3)));
    checkFailure(matrix.setRow(0, Vector(4)));
    checkFailure(matrix.swapRows(0, 2));
    checkFailure(matrix.swapRows(2, 0));
    checkFailure(matrix.xorRows(0, 2));
    checkFailure(matrix.xorRows(2, 0));
    checkFailure(matrix.xorWith(Matrix(3, 3)));
    checkFailure(matrix.xorWith(Matrix(2, 4)));
    checkFailure(matrix.rref(4));
    CHECK(matrix == original);
    checkFailure(Matrix::fromRows({Vector(3), Vector(4)}, 3));
    checkFailure(Matrix(0, 0).getBit(0, 0));
}

TEST_CASE("GF2 backend RREF reports deterministic pivots")
{
    Matrix matrix = makeMatrix(5, {0b01100, 0b00110, 0b00010, 0b01010, 0});
    auto pivots = matrix.rref();
    CHECK(pivots == llvm::SmallVector<size_t>{1, 2, 3});
    CHECK(matrix == makeMatrix(5, {0b00010, 0b00100, 0b01000, 0, 0}));
    checkReduced(matrix, pivots);

    Matrix augmented = makeMatrix(4, {0b1001, 0b1010, 0b1000});
    CHECK(takeValue(augmented.rref(3)) == llvm::SmallVector<size_t>{0, 1});
    CHECK(augmented == makeMatrix(4, {0b1001, 0b1010, 0b1000}));
    CHECK(augmented.rref() == llvm::SmallVector<size_t>{0, 1, 3});
    CHECK(augmented == makeMatrix(4, {0b0001, 0b0010, 0b1000}));

    Matrix multipleAugmented = makeMatrix(5, {0b10101, 0b01010, 0b11111});
    auto prefixPivots = takeValue(multipleAugmented.rref(2));
    CHECK(prefixPivots == llvm::SmallVector<size_t>{0, 1});
    CHECK(multipleAugmented == makeMatrix(5, {0b10101, 0b01010, 0}));
    Matrix unchanged = multipleAugmented;
    CHECK(takeValue(multipleAugmented.rref(0)).empty());
    CHECK(multipleAugmented == unchanged);
}

TEST_CASE("GF2 backend RREF eliminates across word boundaries")
{
    for (size_t width : {63u, 64u, 65u, 129u}) {
        CAPTURE(width);
        Matrix matrix(3, width);
        checkSuccess(matrix.setBit(0, width - 1));
        checkSuccess(matrix.setBit(1, 0));
        checkSuccess(matrix.setBit(1, width - 1));
        checkSuccess(matrix.setBit(2, 0));
        CHECK(matrix.rref() == llvm::SmallVector<size_t>{0, width - 1});
        Matrix expected(3, width);
        checkSuccess(expected.setBit(0, 0));
        checkSuccess(expected.setBit(1, width - 1));
        CHECK(matrix == expected);
        Matrix reduced = matrix;
        matrix.rref();
        CHECK(matrix == reduced);
    }
}

TEST_CASE("GF2 backend exhaustive small systems preserve solutions")
{
    // Exhaust all matrices up to 3 rows by 4 columns, not larger relation sets.
    for (size_t rowCount = 0; rowCount <= 3; ++rowCount) {
        for (size_t columns = 0; columns <= 4; ++columns) {
            unsigned rowMask = (1u << columns) - 1;
            for (unsigned encoding = 0; encoding < (1u << (rowCount * columns));
                 ++encoding) {
                CAPTURE(rowCount);
                CAPTURE(columns);
                CAPTURE(encoding);
                std::vector<unsigned> originalMasks;
                Matrix original(rowCount, columns);
                for (size_t row = 0; row < rowCount; ++row) {
                    unsigned mask = (encoding >> (row * columns)) & rowMask;
                    originalMasks.push_back(mask);
                    for (size_t column = 0; column < columns; ++column)
                        checkSuccess(
                            original.setBit(row, column, (mask >> column) & 1));
                }

                Matrix reduced = original;
                auto pivots = reduced.rref();
                checkReduced(reduced, pivots);
                auto reducedMasks = getMasks(reduced);
                for (unsigned assignment = 0; assignment < (1u << columns);
                     ++assignment)
                    CHECK(
                        satisfies(originalMasks, assignment)
                        == satisfies(reducedMasks, assignment));
                Matrix again = reduced;
                CHECK(again.rref() == pivots);
                CHECK(again == reduced);

                Matrix permuted = original;
                for (size_t row = 0; row < rowCount / 2; ++row)
                    checkSuccess(permuted.swapRows(row, rowCount - row - 1));
                CHECK(permuted.rref() == pivots);
                CHECK(permuted == reduced);

                if (!columns) continue;
                Matrix augmented = original;
                auto prefixPivots = takeValue(augmented.rref(columns - 1));
                checkReduced(augmented, prefixPivots);
                auto augmentedMasks = getMasks(augmented);
                for (unsigned assignment = 0;
                     assignment < (1u << (columns - 1));
                     ++assignment) {
                    unsigned extended = assignment | (1u << (columns - 1));
                    CHECK(
                        satisfies(originalMasks, extended)
                        == satisfies(augmentedMasks, extended));
                }
                Matrix augmentedAgain = augmented;
                CHECK(
                    takeValue(augmentedAgain.rref(columns - 1))
                    == prefixPivots);
                CHECK(augmentedAgain == augmented);
            }
        }
    }
}

TEST_CASE("GF2 backend nullspace agrees with enumerated homogeneous solutions")
{
    for (size_t rows = 0; rows <= 3; ++rows) {
        for (size_t columns = 0; columns <= 4; ++columns) {
            unsigned rowMask = (1u << columns) - 1;
            for (unsigned encoding = 0; encoding < (1u << (rows * columns));
                 ++encoding) {
                CAPTURE(rows);
                CAPTURE(columns);
                CAPTURE(encoding);
                Matrix matrix(rows, columns);
                std::vector<unsigned> masks;
                for (size_t row = 0; row < rows; ++row) {
                    unsigned mask = (encoding >> (row * columns)) & rowMask;
                    masks.push_back(mask);
                    for (size_t column = 0; column < columns; ++column)
                        checkSuccess(
                            matrix.setBit(row, column, (mask >> column) & 1));
                }
                Matrix snapshot = matrix;
                auto basis = matrix.nullspace();
                std::vector<unsigned> directions;
                for (const Vector &direction : basis) {
                    REQUIRE(direction.getSize() == columns);
                    unsigned mask = 0;
                    for (size_t column = 0; column < columns; ++column)
                        if (takeValue(direction.getBit(column)))
                            mask |= 1u << column;
                    directions.push_back(mask);
                }
                std::set<unsigned> generated;
                for (unsigned parameters = 0; parameters < (1u << basis.size());
                     ++parameters) {
                    unsigned point = 0;
                    for (size_t i = 0; i < directions.size(); ++i)
                        if ((parameters >> i) & 1) point ^= directions[i];
                    generated.insert(point);
                }
                CHECK(generated.size() == (1u << basis.size()));
                for (unsigned point = 0; point < (1u << columns); ++point)
                    CHECK(generated.contains(point) == satisfies(masks, point));
                CHECK(matrix == snapshot);
            }
        }
    }
}

TEST_CASE("GF2 backend nullspace spans wide and zero-dimensional spaces")
{
    CHECK(Matrix(3, 0).nullspace().empty());
    auto full = Matrix(0, 129).nullspace();
    REQUIRE(full.size() == 129);
    for (size_t i = 0; i < full.size(); ++i) {
        Vector unit(129);
        checkSuccess(unit.setBit(i));
        CHECK(full[i] == unit);
    }
    Matrix matrix(2, 129);
    for (size_t row = 0; row < 2; ++row) {
        checkSuccess(matrix.setBit(row, 0));
        checkSuccess(matrix.setBit(row, 128));
    }
    auto basis = matrix.nullspace();
    REQUIRE(basis.size() == 128);
    Vector first(129);
    checkSuccess(first.setBit(1));
    CHECK(basis.front() == first);
    Vector last(129);
    checkSuccess(last.setBit(0));
    checkSuccess(last.setBit(128));
    CHECK(basis.back() == last);
    CHECK(makeMatrix(2, {1, 2}).nullspace().empty());
}

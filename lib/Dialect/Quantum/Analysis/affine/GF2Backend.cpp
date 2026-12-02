//===- GF2Backend.cpp - GF(2) backend
//---------------------------------------===//

#include "quantum-mlir/Dialect/Quantum/Analysis/affine/GF2Backend.h"

#include <cassert>
#include <utility>

namespace mlir::quantum::gf2 {

Vector::Vector(size_t size) : size(size), words(size / 64 + (size % 64 != 0), 0)
{}

Vector::Vector(Vector &&other) noexcept
        : size(std::exchange(other.size, 0)),
          words(std::move(other.words))
{}

Vector &Vector::operator=(Vector &&other) noexcept
{
    if (this == &other) return *this;
    size = std::exchange(other.size, 0);
    words = std::move(other.words);
    return *this;
}

bool Vector::getBitUnchecked(size_t index) const
{ return (words[index / 64] >> (index % 64)) & uint64_t{1}; }

void Vector::setBitUnchecked(size_t index, bool value)
{
    uint64_t mask = uint64_t{1} << (index % 64);
    if (value)
        words[index / 64] |= mask;
    else
        words[index / 64] &= ~mask;
}

void Vector::xorUnchecked(const Vector &other)
{
    for (size_t i = 0; i < words.size(); ++i) words[i] ^= other.words[i];
}

llvm::FailureOr<bool> Vector::getBit(size_t index) const
{
    if (index >= size) return llvm::failure();
    return getBitUnchecked(index);
}

llvm::LogicalResult Vector::setBit(size_t index, bool value)
{
    if (index >= size) return llvm::failure();
    setBitUnchecked(index, value);
    return llvm::success();
}

llvm::LogicalResult Vector::xorWith(const Vector &other)
{
    if (size != other.size) return llvm::failure();
    xorUnchecked(other);
    return llvm::success();
}

bool Vector::operator==(const Vector &other) const
{ return size == other.size && words == other.words; }

Matrix::Matrix(size_t numRows, size_t numColumns)
        : numColumns(numColumns),
          rows(numRows, Vector(numColumns))
{}

llvm::FailureOr<Matrix>
Matrix::fromRows(llvm::ArrayRef<Vector> rows, size_t numColumns)
{
    for (const Vector &row : rows)
        if (row.getSize() != numColumns) return llvm::failure();
    Matrix result(0, numColumns);
    result.rows.assign(rows.begin(), rows.end());
    return result;
}

llvm::FailureOr<bool> Matrix::getBit(size_t row, size_t column) const
{
    if (row >= getNumRows() || column >= numColumns) return llvm::failure();
    return rows[row].getBitUnchecked(column);
}

llvm::LogicalResult Matrix::setBit(size_t row, size_t column, bool value)
{
    if (row >= getNumRows() || column >= numColumns) return llvm::failure();
    rows[row].setBitUnchecked(column, value);
    return llvm::success();
}

llvm::FailureOr<Vector> Matrix::getRow(size_t row) const
{
    if (row >= getNumRows()) return llvm::failure();
    return rows[row];
}

llvm::LogicalResult Matrix::setRow(size_t row, const Vector &value)
{
    if (row >= getNumRows()) return llvm::failure();
    if (value.getSize() != numColumns) return llvm::failure();
    rows[row] = value;
    return llvm::success();
}

llvm::LogicalResult Matrix::xorWith(const Matrix &other)
{
    if (getNumRows() != other.getNumRows() || numColumns != other.numColumns)
        return llvm::failure();
    for (size_t i = 0; i < rows.size(); ++i)
        rows[i].xorUnchecked(other.rows[i]);
    return llvm::success();
}

llvm::LogicalResult Matrix::swapRows(size_t first, size_t second)
{
    if (first >= getNumRows() || second >= getNumRows()) return llvm::failure();
    std::swap(rows[first], rows[second]);
    return llvm::success();
}

llvm::LogicalResult Matrix::xorRows(size_t target, size_t source)
{
    if (target >= getNumRows() || source >= getNumRows())
        return llvm::failure();
    rows[target].xorUnchecked(rows[source]);
    return llvm::success();
}

llvm::SmallVector<size_t> Matrix::rref()
{
    auto result = rref(numColumns);
    assert(llvm::succeeded(result) && "Matrix width is a valid pivot limit");
    return std::move(*result);
}

llvm::FailureOr<llvm::SmallVector<size_t>> Matrix::rref(size_t pivotColumnCount)
{
    if (pivotColumnCount > numColumns) return llvm::failure();

    llvm::SmallVector<size_t> pivots;
    for (size_t column = 0;
         column < pivotColumnCount && pivots.size() < rows.size();
         ++column) {
        size_t pivotRow = pivots.size();
        size_t candidate = pivotRow;
        while (candidate < rows.size()
               && !rows[candidate].getBitUnchecked(column))
            ++candidate;
        if (candidate == rows.size()) continue;

        std::swap(rows[pivotRow], rows[candidate]);
        for (size_t row = 0; row < rows.size(); ++row)
            if (row != pivotRow && rows[row].getBitUnchecked(column))
                rows[row].xorUnchecked(rows[pivotRow]);
        pivots.push_back(column);
    }
    return pivots;
}

llvm::SmallVector<Vector> Matrix::nullspace() const
{
    Matrix reduced = *this;
    auto pivots = reduced.rref();
    llvm::SmallVector<Vector> basis;
    size_t nextPivot = 0;
    for (size_t column = 0; column < numColumns; ++column) {
        if (nextPivot < pivots.size() && pivots[nextPivot] == column) {
            ++nextPivot;
            continue;
        }
        Vector direction(numColumns);
        direction.setBitUnchecked(column, true);
        for (size_t row = 0; row < pivots.size(); ++row)
            direction.setBitUnchecked(
                pivots[row],
                reduced.rows[row].getBitUnchecked(column));
        basis.push_back(std::move(direction));
    }
    return basis;
}

bool Matrix::operator==(const Matrix &other) const
{ return numColumns == other.numColumns && rows == other.rows; }

} // namespace mlir::quantum::gf2

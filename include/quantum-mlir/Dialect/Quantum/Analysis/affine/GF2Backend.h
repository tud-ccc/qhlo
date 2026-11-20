//===- GF2Backend.h - GF(2) backend ------------------------------*- C++
//-*-===//

#ifndef QUANTUM_MLIR_DIALECT_QUANTUM_ANALYSIS_AFFINE_GF2BACKEND_H
#define QUANTUM_MLIR_DIALECT_QUANTUM_ANALYSIS_AFFINE_GF2BACKEND_H

#include <cstddef>
#include <cstdint>
#include <llvm/ADT/ArrayRef.h>
#include <llvm/ADT/SmallVector.h>
#include <llvm/Support/LogicalResult.h>
#include <vector>

namespace mlir::quantum::gf2 {

/// Value-type backend boundary for binary vectors. Clients do not depend on
/// the packed storage, allowing another implementation to replace it later.
/// Invalid indices or dimensions return failure without changing the value.
class Vector {
public:
    explicit Vector(size_t size = 0);
    Vector(const Vector &) = default;
    Vector &operator=(const Vector &) = default;
    Vector(Vector &&other) noexcept;
    Vector &operator=(Vector &&other) noexcept;

    size_t getSize() const { return size; }
    llvm::FailureOr<bool> getBit(size_t index) const;
    llvm::LogicalResult setBit(size_t index, bool value = true);
    llvm::LogicalResult xorWith(const Vector &other);

    bool operator==(const Vector &other) const;

private:
    friend class Matrix;

    bool getBitUnchecked(size_t index) const;
    void setBitUnchecked(size_t index, bool value);
    void xorUnchecked(const Vector &other);

    size_t size;
    std::vector<uint64_t> words;
};

/// Binary matrices retain both dimensions even when either dimension is zero.
/// Public operations expose values, not mutable access to backend storage.
class Matrix {
public:
    Matrix(size_t numRows, size_t numColumns);

    static llvm::FailureOr<Matrix>
    fromRows(llvm::ArrayRef<Vector> rows, size_t numColumns);

    size_t getNumRows() const { return rows.size(); }
    size_t getNumColumns() const { return numColumns; }
    llvm::FailureOr<bool> getBit(size_t row, size_t column) const;
    llvm::LogicalResult setBit(size_t row, size_t column, bool value = true);
    llvm::FailureOr<Vector> getRow(size_t row) const;
    llvm::LogicalResult setRow(size_t row, const Vector &value);
    llvm::LogicalResult xorWith(const Matrix &other);
    llvm::LogicalResult swapRows(size_t first, size_t second);
    /// Replace the target row with its XOR with the source row.
    llvm::LogicalResult xorRows(size_t target, size_t source);

    /// Reduce in place, choosing pivots in increasing column order and the
    /// first available row. Returned columns correspond to successive pivot
    /// rows; their count is the rank. All rows are retained, including zero
    /// rows.
    llvm::SmallVector<size_t> rref();
    /// Only the leading pivotColumnCount columns may supply pivots. Row
    /// operations still transform every column, including augmented columns.
    /// With a restricted prefix, the result is reduced with respect to that
    /// prefix; trailing columns are not independently reduced or interpreted.
    llvm::FailureOr<llvm::SmallVector<size_t>> rref(size_t pivotColumnCount);

    /// Return an independent basis of the homogeneous nullspace. Each vector
    /// has one coordinate per column; free columns are chosen in increasing
    /// order. All columns are variables, with no augmented-column semantics.
    /// The original matrix is unchanged.
    llvm::SmallVector<Vector> nullspace() const;

    bool operator==(const Matrix &other) const;

private:
    size_t numColumns;
    std::vector<Vector> rows;
};

} // namespace mlir::quantum::gf2

#endif // QUANTUM_MLIR_DIALECT_QUANTUM_ANALYSIS_AFFINE_GF2BACKEND_H

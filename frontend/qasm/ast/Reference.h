/// Ordered references to existing quantum storage.
#ifndef QUANTUM_MLIR_FRONTEND_QASM_AST_REFERENCE_H
#define QUANTUM_MLIR_FRONTEND_QASM_AST_REFERENCE_H

#include <cassert>
#include <cstdint>
#include <vector>

namespace quantum::frontend::ast {
struct Symbol;

/// A nonempty progression into an allocation or parameter root.
/// The end bound is inclusive, strides are nonzero, and indices are
/// nonnegative.
struct ReferenceSegment {
    Symbol* root;
    int64_t start;
    int64_t stride;
    int64_t end;

    uint64_t size() const
    {
        assert(stride && start >= 0 && end >= 0);
        assert((stride > 0 && start <= end) || (stride < 0 && start >= end));
        uint64_t distance = stride > 0 ? uint64_t(end) - uint64_t(start)
                                       : uint64_t(start) - uint64_t(end);
        uint64_t step =
            stride > 0 ? uint64_t(stride) : uint64_t(0) - uint64_t(stride);
        return distance / step + 1;
    }
};

/// Segments retain logical order; extent is the sum of their sizes.
struct ReferenceView {
    std::vector<ReferenceSegment> segments;
    uint64_t extent = 0;
};

/// Equal root/index pairs identify the same storage location, including
/// aliases.
struct ReferenceLocation {
    Symbol* root;
    int64_t index;
    bool operator==(const ReferenceLocation &) const = default;
};
} // namespace quantum::frontend::ast
#endif

//===- QILLRAccess.h - Constant register access resolution --------*- C++
//-*-===//
//
//===----------------------------------------------------------------------===//

#ifndef QUANTUM_MLIR_DIALECT_QILLR_IR_QILLRACCESS_H
#define QUANTUM_MLIR_DIALECT_QILLR_IR_QILLRACCESS_H

#include "mlir/IR/Value.h"
#include "mlir/Support/LogicalResult.h"

#include "llvm/ADT/SmallVector.h"

#include <cstdint>
#include <utility>

namespace mlir {
namespace qillr {

struct RegisterAccessSegment {
    Value reg;
    int64_t start;
    int64_t stride;
    uint64_t count;
};

struct ResolvedRegisterAccess {
    llvm::SmallVector<RegisterAccessSegment> segments;
    uint64_t count = 0;
    /// Opaque producers are retained as symbolic roots, not allocation proofs.
    bool hasUnknownProvenance = false;

    /// Resolve a logical position without enumerating the selected elements.
    /// A size-one reference also supplies any requested broadcast lane.
    std::pair<Value, int64_t> getElement(uint64_t position) const;
};

/// A query never treats distinct external references as proven disjoint.
enum class ReferenceOverlap { Disjoint, Overlapping, Unknown };

/// Resolve references without mutation, diagnostics, or element enumeration.
/// Allocations and block arguments are roots; other producers are opaque roots
/// with hasUnknownProvenance set. No interprocedural binding is attempted.
/// Requires structurally valid operations; failure denotes invalid register
/// types, view descriptors, bounds, or overflowing extents.
FailureOr<ResolvedRegisterAccess> resolveRegisterReference(Value reference);

/// Select logical positions from a successfully resolved reference. Size must
/// be positive.
/// This has the same nonmutating, diagnostic-free failure contract.
FailureOr<ResolvedRegisterAccess> selectRegisterReference(
    const ResolvedRegisterAccess &reference,
    int64_t offset,
    int64_t size,
    int64_t stride = 1);

/// Inputs must be successfully resolved references. Overlap takes precedence
/// over unknown provenance when any pair provably shares a location.
ReferenceOverlap getRegisterOverlap(
    const ResolvedRegisterAccess &lhs,
    const ResolvedRegisterAccess &rhs);
ReferenceOverlap
getRegisterSelfOverlap(const ResolvedRegisterAccess &reference);

} // namespace qillr
} // namespace mlir

#endif

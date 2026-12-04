//===- QILLRAccess.h - Constant register access resolution --------*- C++
//-*-===//
//
//===----------------------------------------------------------------------===//

#ifndef QUANTUM_MLIR_DIALECT_QILLR_IR_QILLRACCESS_H
#define QUANTUM_MLIR_DIALECT_QILLR_IR_QILLRACCESS_H

#include "mlir/IR/Attributes.h"
#include "mlir/IR/ValueRange.h"
#include "mlir/Support/LogicalResult.h"

#include "llvm/ADT/SmallVector.h"
#include "llvm/ADT/StringRef.h"

#include <cstdint>
#include <optional>
#include <utility>

namespace mlir {
class Operation;
namespace qillr {

/// One logical operand is the concatenation of its physical register operands.
/// A missing access list selects whole registers; unit entries allow whole
/// registers to be mixed with scalar and range selections in an explicit list.
struct RegisterOperandGroup {
    ValueRange registers;
    ArrayAttr accesses;
    std::optional<int64_t> legacyIndex;
    llvm::StringRef accessName;
    llvm::StringRef indexName;
};

struct RegisterAccessSegment {
    Value reg;
    int64_t start;
    int64_t stride;
    uint64_t count;
};

struct ResolvedRegisterAccess {
    llvm::SmallVector<RegisterAccessSegment> segments;
    uint64_t count = 0;
    bool scalar = false;

    /// Resolve a logical position without enumerating the selected elements.
    std::pair<Value, int64_t> getElement(uint64_t position) const;
};

llvm::SmallVector<RegisterOperandGroup> getRegisterOperandGroups(Operation* op);

/// Resolve and verify constant accesses, emitting operation diagnostics on
/// invalid descriptors. This is intended for verifiers and pass preconditions,
/// not pattern match failures.
FailureOr<ResolvedRegisterAccess>
resolveRegisterAccess(Operation* op, const RegisterOperandGroup &group);

FailureOr<llvm::SmallVector<ResolvedRegisterAccess>>
resolveRegisterAccesses(Operation* op);

LogicalResult verifyRegisterAccesses(Operation* op);

/// Expand register-wide, strided, and concatenated operations into indexed
/// operations for consumers that require individual storage locations.
LogicalResult expandRegisterAccesses(Operation* root);

} // namespace qillr
} // namespace mlir

#endif

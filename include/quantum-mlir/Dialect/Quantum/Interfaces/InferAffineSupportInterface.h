/// Solver-independent inference of quantum basis support.

#ifndef MLIR_QUANTUM_INTERFACES_INFERAFFINESUPPORTINTERFACE_H
#define MLIR_QUANTUM_INTERFACES_INFERAFFINESUPPORTINTERFACE_H

#include "quantum-mlir/Dialect/Quantum/Analysis/affine/AffineExpr.h"

#include <llvm/ADT/ArrayRef.h>
#include <llvm/ADT/SmallVector.h>
#include <llvm/Support/LogicalResult.h>
#include <mlir/IR/OpDefinition.h>

namespace mlir::quantum {

/// Predicates in register lane order, without analysis-owned storage.
using AffineSupportTuple = llvm::SmallVector<gf2::AffineExpr>;

} // namespace mlir::quantum

#include "quantum-mlir/Dialect/Quantum/Interfaces/InferAffineSupportInterface.h.inc"

#endif // MLIR_QUANTUM_INTERFACES_INFERAFFINESUPPORTINTERFACE_H

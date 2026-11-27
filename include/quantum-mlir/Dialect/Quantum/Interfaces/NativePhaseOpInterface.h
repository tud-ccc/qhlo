/// Native powers of T, without an additional scalar phase.

#ifndef MLIR_QUANTUM_INTERFACES_NATIVEPHASEOPINTERFACE_H
#define MLIR_QUANTUM_INTERFACES_NATIVEPHASEOPINTERFACE_H

#include <llvm/ADT/APInt.h>
#include <mlir/IR/Builders.h>
#include <mlir/IR/OpDefinition.h>

namespace mlir::quantum {

/// Applies diag(1, exp(i*pi*exponent/4)) to each lane using T/Tdg and S/Sdg.
/// Reduces the exponent modulo eight; zero returns the input unchanged.
Value createNativePhase(
    OpBuilder &builder,
    Location loc,
    Value qubits,
    const llvm::APInt &exponent);

} // namespace mlir::quantum

#include "quantum-mlir/Dialect/Quantum/Interfaces/NativePhaseOpInterface.h.inc"

#endif // MLIR_QUANTUM_INTERFACES_NATIVEPHASEOPINTERFACE_H

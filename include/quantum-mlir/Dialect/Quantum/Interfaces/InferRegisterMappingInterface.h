/// Declares the register-mapping inference interface.

#ifndef QUANTUM_MLIR_INTERFACES_INFERREGISTERMAPPINGINTERFACE_H
#define QUANTUM_MLIR_INTERFACES_INFERREGISTERMAPPINGINTERFACE_H

#include "quantum-mlir/Dialect/Quantum/Analysis/RegisterMapping.h"

#include <llvm/ADT/STLFunctionalExtras.h>
#include <mlir/IR/OpDefinition.h>

namespace mlir::quantum {

/// Report a lattice value for each quantum result, including uninitialized and
/// unknown values. Classical results do not carry register provenance.
using SetRegisterMappingFn =
    llvm::function_ref<void(Value, const RegisterMappingValue &)>;

class InferRegisterMappingInterface;

namespace registermapping::detail {

/// Forward quantum operand mappings to quantum results in positional order.
/// Operations that change this correspondence must supply a custom transfer.
void defaultInferResultMappings(
    InferRegisterMappingInterface interface,
    ArrayRef<RegisterMappingValue> operandMappings,
    SetRegisterMappingFn setResultMapping);

} // namespace registermapping::detail
} // namespace mlir::quantum

#include "quantum-mlir/Dialect/Quantum/Interfaces/InferRegisterMappingInterface.h.inc"

#endif // QUANTUM_MLIR_INTERFACES_INFERREGISTERMAPPINGINTERFACE_H

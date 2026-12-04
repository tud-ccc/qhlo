/// Default register-mapping inference for quantum operations.

#include "quantum-mlir/Dialect/Quantum/Interfaces/InferRegisterMappingInterface.h"

#include "quantum-mlir/Dialect/Quantum/IR/QuantumTypes.h"
#include "quantum-mlir/Dialect/Quantum/Interfaces/InferRegisterMappingInterface.cpp.inc"

#include <llvm/ADT/STLExtras.h>
#include <llvm/ADT/SmallVector.h>

namespace mlir::quantum::registermapping::detail {

void defaultInferResultMappings(
    InferRegisterMappingInterface interface,
    ArrayRef<RegisterMappingValue> operandMappings,
    SetRegisterMappingFn setResultMapping)
{
    assert(operandMappings.size() == interface->getNumOperands());
    llvm::SmallVector<const RegisterMappingValue*> quantumInputs;
    for (auto [operand, mapping] :
         llvm::zip_equal(interface->getOperands(), operandMappings))
        if (llvm::isa<QubitType>(operand.getType()))
            quantumInputs.push_back(&mapping);

    size_t index = 0;
    for (Value result : interface->getResults()) {
        if (!llvm::isa<QubitType>(result.getType())) continue;
        setResultMapping(
            result,
            index < quantumInputs.size() ? *quantumInputs[index]
                                         : RegisterMappingValue::unknown());
        ++index;
    }
}

} // namespace mlir::quantum::registermapping::detail

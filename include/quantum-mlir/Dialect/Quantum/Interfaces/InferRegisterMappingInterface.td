// Defines register-mapping inference for quantum operations.

#ifndef QUANTUM_MLIR_INTERFACES_INFERREGISTERMAPPINGINTERFACE
#define QUANTUM_MLIR_INTERFACES_INFERREGISTERMAPPINGINTERFACE

include "mlir/IR/OpBase.td"

def InferRegisterMappingInterface : OpInterface<"InferRegisterMappingInterface"> {
  let description = [{
    Computes exact ordered register provenance for quantum results. Each operand
    has a lattice value: uninitialized, known mapping, or unknown. Transfers must
    preserve these distinctions and must not inspect an unavailable mapping.
    Classical operands do not constrain quantum register provenance.
  }];
  let cppNamespace = "::mlir::quantum";
  let methods = [
    InterfaceMethod<[{
      Infer quantum result mappings from operand lattice values. operandMappings
      contains one entry per operand, including classical operands. Invoke
      setResultMapping for every quantum result, even if its mapping is
      uninitialized or unknown. Do not assign provenance to classical results.

      The default implementation forwards quantum operands to quantum results
      in order. Operations with another correspondence must override it.
    }],
    /*retTy=*/"void",
    /*methodName=*/"inferResultMappings",
    /*args=*/(ins
      "::llvm::ArrayRef<::mlir::quantum::RegisterMappingValue>":$operandMappings,
      "::mlir::quantum::SetRegisterMappingFn":$setResultMapping),
    /*methodBody=*/"",
    /*defaultImplementation=*/[{
      ::mlir::quantum::registermapping::detail::defaultInferResultMappings(
        $_op, operandMappings, setResultMapping);
    }]>
  ];
}

#endif // QUANTUM_MLIR_INTERFACES_INFERREGISTERMAPPINGINTERFACE

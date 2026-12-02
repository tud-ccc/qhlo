//===- NativePhaseOpInterface.td - Native phase gates ------*- tablegen -*-===//

#ifndef MLIR_QUANTUM_INTERFACES_NATIVEPHASEOPINTERFACE
#define MLIR_QUANTUM_INTERFACES_NATIVEPHASEOPINTERFACE

include "mlir/IR/OpBase.td"

def NativePhaseOpInterface : OpInterface<"NativePhaseOpInterface"> {
  let cppNamespace = "::mlir::quantum";
  let description = [{
    Applies diag(1, exp(i*pi*k/4)) independently to each register lane, with
    no additional scalar phase. The operation has one quantum operand and
    one result of the same type.
  }];
  let methods = [
    InterfaceMethod<[{Returns the exponent k as a three-bit integer.}],
      "::llvm::APInt", "getExponent", (ins)>
  ];
}

#endif // MLIR_QUANTUM_INTERFACES_NATIVEPHASEOPINTERFACE

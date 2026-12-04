//===- Types.td - Quantum dialect types ------------------*- tablegen -*-===//
//
// This is the definitions file for the Quantum dialect types.
//
//===----------------------------------------------------------------------===//

#ifndef QUANTUM_TYPES
#define QUANTUM_TYPES

include "quantum-mlir/Dialect/Quantum/IR/QuantumBase.td"
include "quantum-mlir/Dialect/QPU/Interfaces/MeasurementSourceInterface.td"

def Quantum_QubitType : Quantum_Type<"Qubit"> {
  let mnemonic = "qubit";
  let summary = "Statically sized qubit register type";
  let description = [{
    An SSA value representing a quantum register containing `size` qubits.
    The size is a positive, compile-time integer; zero-sized registers and
    dynamic sizes are not supported. `!quantum.qubit<1>` represents a single
    qubit, while larger sizes represent registers of multiple qubits.

    The size is part of the type, so registers of different sizes have
    different types. The type does not encode physical qubit identities or
    the quantum state of the register.

    Examples:

    ```mlir
    !quantum.qubit<1>
    !quantum.qubit<4>
    ```
  }];
  
  let parameters = (ins
    "int64_t":$size
  );

  let assemblyFormat = "`<` $size `>`";

  let extraClassDeclaration = [{
    bool isSingleQubit() const;
  }];

  let genVerifyDecl = 1;
}

def Quantum_MeasurementType : Quantum_Type<"Measurement", [
  QPU_MeasurementSourceInterface
]> {
  let extraClassDeclaration = [{
    bool isMutable() const { return false; }
  }];
  let mnemonic = "measurement";
  let summary = "Statically sized measurement result type";
  let description = [{
    An immutable SSA snapshot of `size` classical measurement bits.
    The size is a positive, compile-time integer; zero-sized results and
    dynamic sizes are not supported. The size counts bits, not dimensions,
    and is part of the type.

    This type implements `MeasurementSourceInterface` with `isMutable()`
    returning false. Later measurements do not change the bits represented
    by an existing value. Use `qpu.to_bits` to read the classical bits.

    Examples:

    ```mlir
    !quantum.measurement<1>
    !quantum.measurement<4>
    ```
  }];
  let parameters = (ins "int64_t":$size);
  let assemblyFormat = "`<` $size `>`";
  let genVerifyDecl = 1;
}

#endif

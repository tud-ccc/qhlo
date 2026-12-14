//===- Types.td - QPU dialect types -------------------------*- tablegen -*-===//
//
// This is the definitions file for the QPU dialect types.
//
//===----------------------------------------------------------------------===//

#ifndef QPU_TYPES
#define QPU_TYPES

include "quantum-mlir/Dialect/QPU/IR/QPUAttributes.td"
include "mlir/IR/BuiltinTypeInterfaces.td"
include "quantum-mlir/Dialect/QPU/Interfaces/MeasurementSourceInterface.td"

def QPU_MeasurementType : QPU_Type<"Measurement", [
  QPU_MeasurementSourceInterface
]> {
  let mnemonic = "measurement";
  let summary = "Statically sized measurement result type";
  let description = [{
    An immutable logical outcome of measuring `size` ordered qubits.
    The type does not prescribe physical result storage or placement.
    The size is a positive, compile-time integer; zero-sized results and
    dynamic sizes are not supported. The size counts bits, not dimensions,
    and is part of the type.

    This type implements `MeasurementSourceInterface`.
    Later measurements do not change the bits represented
    by an existing value. Use `qpu.to_bits` to read the classical bits.

    Examples:

    ```mlir
    !qpu.measurement<1>
    !qpu.measurement<4>
    ```
  }];
  let parameters = (ins "int64_t":$size);
  let assemblyFormat = "`<` $size `>`";
  let genVerifyDecl = 1;
}

def QPU_BitSequence : AnyTypeOf<[
    1DTensorOf<[I1]>,
    MemRefRankOf<[I1], [1]>
  ], "rank-one tensor or memref of i1", "::mlir::ShapedType">;

def QPU_MeasurementSource : Type<
    CPred<"::llvm::isa<::mlir::qpu::MeasurementSourceInterface>($_self)">,
    "measurement source">;

#endif // QPU_TYPES

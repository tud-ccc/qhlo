//===- MeasurementSourceInterface.td ----------------------*- tablegen -*-===//
#ifndef QPU_MEASUREMENT_SOURCE_INTERFACE
#define QPU_MEASUREMENT_SOURCE_INTERFACE

include "mlir/IR/Interfaces.td"

def QPU_MeasurementSourceInterface : TypeInterface<"MeasurementSourceInterface"> {
  let cppNamespace = "::mlir::qpu";
  let description = [{
    An immutable source of classical measurement bits. Existing values retain
    their outcomes independently of later measurements or storage assignment.
  }];
  let methods = [
    InterfaceMethod<"The positive static number of measurement bits.",
                    "int64_t", "getSize", (ins)>
  ];
}

#endif // QPU_MEASUREMENT_SOURCE_INTERFACE

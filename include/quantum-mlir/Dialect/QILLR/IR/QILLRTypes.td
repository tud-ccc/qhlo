//===- Types.td - QILLR dialect types ------------------*- tablegen -*-===//
//
// This is the definitions file for the QILLR dialect types.
//
//===----------------------------------------------------------------------===//

#ifndef QILLR_TYPES
#define QILLR_TYPES

include "quantum-mlir/Dialect/QILLR/IR/QILLRAttributes.td"
include "mlir/IR/BuiltinTypeInterfaces.td"
include "quantum-mlir/Dialect/QPU/Interfaces/MeasurementSourceInterface.td"

def QILLR_QRegType : QILLR_Type<"QReg"> {
  let mnemonic = "qreg";
  let summary = "Fixed-size reference to quantum register storage";
  let description = [{
    References `size` ordered qubit locations. The positive, static extent counts
    accessible elements, not necessarily the backing allocation's size.
    References may alias; allocation operations own storage.
  }];
  let parameters = (ins "int64_t":$size);
  let assemblyFormat = "`<` $size `>`";
  let genVerifyDecl = 1;
}

def QILLR_RRegType : QILLR_Type<"RReg", [
  QPU_MeasurementSourceInterface
]> {
  let extraClassDeclaration = [{
    bool isMutable() const { return true; }
  }];
  let mnemonic = "rreg";
  let summary = "Fixed-size reference to mutable measurement result storage";
  let description = [{
    References `size` ordered, mutable measurement result locations. The extent
    is positive and static. References may alias; allocation operations own
    storage. Writes are visible through all aliases.
  }];
  let parameters = (ins "int64_t":$size);
  let assemblyFormat = "`<` $size `>`";
  let genVerifyDecl = 1;
}


#endif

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
    References an ordered collection of qubit storage locations. The extent is
    the number of accessible elements, not necessarily the backing allocation's
    size. Ownership belongs to the allocation operation, not the reference type.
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
    References an ordered collection of measurement result storage locations.
    The extent is the number of accessible elements. Ownership belongs to the
    allocation operation, not the reference type.
  }];
  let parameters = (ins "int64_t":$size);
  let assemblyFormat = "`<` $size `>`";
  let genVerifyDecl = 1;
}


#endif

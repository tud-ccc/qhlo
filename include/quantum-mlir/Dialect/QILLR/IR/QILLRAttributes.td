//===- Attributes.td - QILLR dialect attributes ------------*- tablegen -*-===//
//
// This is the definitions file for the QILLR dialect attributes.
//
//===----------------------------------------------------------------------===//

#ifndef QILLR_ATTRIBUTES
#define QILLR_ATTRIBUTES

include "quantum-mlir/Dialect/QILLR/IR/QILLRBase.td"

class QILLR_Attr<string name, string attrMnemonic, list<Trait> traits = []>
    : AttrDef<QILLR_Dialect, name, traits> {
  let mnemonic = attrMnemonic;
}

def QILLR_RangeAttr : QILLR_Attr<"Range", "range"> {
  let summary = "An inclusive constant strided register selection";
  let description = [{
    Selects start, start + stride, ... up to the inclusive stop bound.
    Stride must be nonzero and point towards stop. Indices are nonnegative;
    bounds are checked against the selected register by the consuming operation.
  }];
  let parameters = (ins "int64_t":$start, "int64_t":$stop,
                        "int64_t":$stride);
  let assemblyFormat = "`<` `start` `=` $start `,` `stop` `=` $stop `,` `stride` `=` $stride `>`";
  let genVerifyDecl = 1;
  let extraClassDeclaration = [{
    uint64_t getNumElements() const;
  }];
}

#endif // QILLR_ATTRIBUTES

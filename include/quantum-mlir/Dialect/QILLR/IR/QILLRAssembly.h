//===- QILLRAssembly.h - QILLR assembly directives ----------------*- C++
//-*-===//
//
//===----------------------------------------------------------------------===//

#ifndef QUANTUM_MLIR_DIALECT_QILLR_IR_QILLRASSEMBLY_H
#define QUANTUM_MLIR_DIALECT_QILLR_IR_QILLRASSEMBLY_H

#include "mlir/IR/OpImplementation.h"

namespace mlir::qillr {

/// Subview size and stride default to one when omitted.
ParseResult
parseSubviewShape(OpAsmParser &parser, IntegerAttr &size, IntegerAttr &stride);
void printSubviewShape(
    OpAsmPrinter &printer,
    Operation* op,
    IntegerAttr size,
    IntegerAttr stride);

} // namespace mlir::qillr

#endif

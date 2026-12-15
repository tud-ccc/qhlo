//===- QILLRAssembly.h - QILLR assembly directives ----------------*- C++
//-*-===//
//
//===----------------------------------------------------------------------===//

#ifndef QUANTUM_MLIR_DIALECT_QILLR_IR_QILLRASSEMBLY_H
#define QUANTUM_MLIR_DIALECT_QILLR_IR_QILLRASSEMBLY_H

#include "mlir/IR/OpImplementation.h"

namespace mlir::qillr {

/// Subview stop defaults to start, and stride to one when omitted.
ParseResult parseSubviewRange(
    OpAsmParser &parser,
    IntegerAttr start,
    IntegerAttr &stop,
    IntegerAttr &stride);
void printSubviewRange(
    OpAsmPrinter &printer,
    Operation* op,
    IntegerAttr start,
    IntegerAttr stop,
    IntegerAttr stride);

} // namespace mlir::qillr

#endif

//===- QILLRAssembly.h - QILLR assembly directives ----------------*- C++
//-*-===//
//
//===----------------------------------------------------------------------===//

#ifndef QUANTUM_MLIR_DIALECT_QILLR_IR_QILLRASSEMBLY_H
#define QUANTUM_MLIR_DIALECT_QILLR_IR_QILLRASSEMBLY_H

#include "mlir/IR/OpImplementation.h"
#include "mlir/IR/ValueRange.h"

#include <cstdint>
#include <optional>

namespace mlir::qillr {

/// Subview size and stride default to one when omitted.
ParseResult
parseSubviewShape(OpAsmParser &parser, IntegerAttr &size, IntegerAttr &stride);
void printSubviewShape(
    OpAsmPrinter &printer,
    Operation* op,
    IntegerAttr size,
    IntegerAttr stride);

/// Parse and print a register or a concatenation with optional selections.
ParseResult parseRegisterAccess(
    OpAsmParser &parser,
    SmallVectorImpl<OpAsmParser::UnresolvedOperand> &operands,
    ArrayAttr &accesses,
    std::optional<int64_t> &index);
void printRegisterAccess(
    OpAsmPrinter &printer,
    Operation* op,
    OperandRange operands,
    ArrayAttr accesses,
    std::optional<int64_t> index);

/// Barrier accesses additionally support the legacy index list.
ParseResult parseBarrierAccess(
    OpAsmParser &parser,
    SmallVectorImpl<OpAsmParser::UnresolvedOperand> &operands,
    ArrayAttr &accesses,
    ArrayAttr &indices);
void printBarrierAccess(
    OpAsmPrinter &printer,
    Operation* op,
    OperandRange operands,
    ArrayAttr accesses,
    ArrayAttr indices);

/// Calls select each argument independently, without concatenation syntax.
ParseResult parseCallArguments(
    OpAsmParser &parser,
    SmallVectorImpl<OpAsmParser::UnresolvedOperand> &operands,
    ArrayAttr &accesses);
void printCallArguments(
    OpAsmPrinter &printer,
    Operation* op,
    OperandRange operands,
    ArrayAttr accesses);

/// Preserve metadata while rejecting access descriptors outside operand
/// brackets.
ParseResult parseAccessAttrs(
    OpAsmParser &parser,
    NamedAttrList &attrs,
    ArrayRef<StringRef> accessNames);
void printAccessAttrs(
    OpAsmPrinter &printer,
    Operation* op,
    DictionaryAttr attrs,
    ArrayRef<StringRef> accessNames);

/// Partition the flat type list using the already parsed operand groups.
ParseResult parseRegisterTypes(
    OpAsmParser &parser,
    SmallVectorImpl<Type> &types0,
    SmallVectorImpl<Type> &types1,
    ArrayRef<OpAsmParser::UnresolvedOperand> operands0,
    ArrayRef<OpAsmParser::UnresolvedOperand> operands1);
void printRegisterTypes(
    OpAsmPrinter &printer,
    Operation* op,
    TypeRange types0,
    TypeRange types1,
    OperandRange,
    OperandRange);

ParseResult parseRegisterTypes(
    OpAsmParser &parser,
    SmallVectorImpl<Type> &types0,
    SmallVectorImpl<Type> &types1,
    SmallVectorImpl<Type> &types2,
    ArrayRef<OpAsmParser::UnresolvedOperand> operands0,
    ArrayRef<OpAsmParser::UnresolvedOperand> operands1,
    ArrayRef<OpAsmParser::UnresolvedOperand> operands2);
void printRegisterTypes(
    OpAsmPrinter &printer,
    Operation* op,
    TypeRange types0,
    TypeRange types1,
    TypeRange types2,
    OperandRange,
    OperandRange,
    OperandRange);

} // namespace mlir::qillr

#endif

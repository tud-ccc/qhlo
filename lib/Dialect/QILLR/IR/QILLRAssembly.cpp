//===- QILLRAssembly.cpp - Assembly directives for register accesses
//--------===//
//
//===----------------------------------------------------------------------===//

#include "quantum-mlir/Dialect/QILLR/IR/QILLRAssembly.h"

#include "mlir/Interfaces/FunctionImplementation.h"
#include "quantum-mlir/Dialect/QILLR/IR/QILLROps.h"

namespace mlir::qillr {
ParseResult
parseSubviewShape(OpAsmParser &parser, IntegerAttr &size, IntegerAttr &stride)
{
    int64_t sizeValue = 1, strideValue = 1;
    if (succeeded(parser.parseOptionalLSquare())) {
        if (parser.parseInteger(sizeValue) || parser.parseRSquare())
            return failure();
        if (succeeded(parser.parseOptionalLSquare()))
            if (parser.parseInteger(strideValue) || parser.parseRSquare())
                return failure();
    }
    size = parser.getBuilder().getI64IntegerAttr(sizeValue);
    stride = parser.getBuilder().getI64IntegerAttr(strideValue);
    return success();
}

void printSubviewShape(
    OpAsmPrinter &printer,
    Operation* op,
    IntegerAttr size,
    IntegerAttr stride)
{
    if (size.getInt() != 1 || stride.getInt() != 1)
        printer << '[' << size.getInt() << ']';
    if (stride.getInt() != 1) printer << " [" << stride.getInt() << ']';
}

ParseResult GateOp::parse(OpAsmParser &parser, OperationState &result)
{
    auto buildType = [](Builder &builder,
                        ArrayRef<Type> arguments,
                        ArrayRef<Type> results,
                        function_interface_impl::VariadicFlag,
                        std::string &) {
        return builder.getFunctionType(arguments, results);
    };
    return function_interface_impl::parseFunctionOp(
        parser,
        result,
        false,
        getFunctionTypeAttrName(result.name),
        buildType,
        getArgAttrsAttrName(result.name),
        getResAttrsAttrName(result.name));
}

void GateOp::print(OpAsmPrinter &printer)
{
    function_interface_impl::printFunctionOp(
        printer,
        *this,
        false,
        getFunctionTypeAttrName(),
        getArgAttrsAttrName(),
        getResAttrsAttrName());
}

} // namespace mlir::qillr

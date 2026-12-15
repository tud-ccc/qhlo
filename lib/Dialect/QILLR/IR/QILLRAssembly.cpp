//===- QILLRAssembly.cpp - Assembly directives for register accesses
//--------===//
//
//===----------------------------------------------------------------------===//

#include "quantum-mlir/Dialect/QILLR/IR/QILLRAssembly.h"

#include "mlir/Interfaces/FunctionImplementation.h"
#include "quantum-mlir/Dialect/QILLR/IR/QILLROps.h"

namespace mlir::qillr {
ParseResult parseSubviewRange(
    OpAsmParser &parser,
    IntegerAttr start,
    IntegerAttr &stop,
    IntegerAttr &stride)
{
    int64_t stopValue = start.getInt(), strideValue = 1;
    if (succeeded(parser.parseOptionalLSquare())) {
        if (parser.parseInteger(stopValue) || parser.parseRSquare())
            return failure();
        if (succeeded(parser.parseOptionalLSquare()))
            if (parser.parseInteger(strideValue) || parser.parseRSquare())
                return failure();
    }
    stop = parser.getBuilder().getI64IntegerAttr(stopValue);
    stride = parser.getBuilder().getI64IntegerAttr(strideValue);
    return success();
}

void printSubviewRange(
    OpAsmPrinter &printer,
    Operation* op,
    IntegerAttr start,
    IntegerAttr stop,
    IntegerAttr stride)
{
    if (stop.getInt() != start.getInt() || stride.getInt() != 1)
        printer << '[' << stop.getInt() << ']';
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

//===- QILLRAssembly.cpp - Assembly directives for register accesses
//--------===//
//
//===----------------------------------------------------------------------===//

#include "quantum-mlir/Dialect/QILLR/IR/QILLRAssembly.h"

#include "mlir/Interfaces/FunctionImplementation.h"
#include "quantum-mlir/Dialect/QILLR/IR/QILLRAttributes.h"
#include "quantum-mlir/Dialect/QILLR/IR/QILLROps.h"

#include "llvm/ADT/STLExtras.h"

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

namespace {

struct ParsedAccessGroup {
    SmallVector<OpAsmParser::UnresolvedOperand> registers;
    SmallVector<Attribute> accesses;
};

// Register slices follow QASM's start:stride:stop order, with inclusive stop.
// A two-field slice uses stride one; a scalar has only one integer.
static ParseResult
parseAccessSuffix(OpAsmParser &parser, SmallVectorImpl<Attribute> &accesses)
{
    Attribute access = parser.getBuilder().getUnitAttr();
    if (succeeded(parser.parseOptionalLSquare())) {
        auto loc = parser.getCurrentLocation();
        int64_t start;
        if (parser.parseInteger(start)) return failure();
        if (succeeded(parser.parseOptionalColon())) {
            int64_t stop, stride = 1;
            if (parser.parseInteger(stop)) return failure();
            if (succeeded(parser.parseOptionalColon())) {
                stride = stop;
                if (parser.parseInteger(stop)) return failure();
            }
            access = RangeAttr::getChecked(
                [&] {
                    return parser.emitError(loc, "invalid register range: ");
                },
                parser.getContext(),
                start,
                stop,
                stride);
            if (!access) return failure();
        } else {
            access = parser.getBuilder().getIndexAttr(start);
        }
        if (parser.parseRSquare()) return failure();
    }
    accesses.push_back(access);
    return success();
}

static ParseResult
parseSelectedOperand(OpAsmParser &parser, ParsedAccessGroup &group)
{
    OpAsmParser::UnresolvedOperand operand;
    if (parser.parseOperand(operand)) return failure();
    group.registers.push_back(operand);
    return parseAccessSuffix(parser, group.accesses);
}

static ParseResult
parseAccessGroup(OpAsmParser &parser, ParsedAccessGroup &group)
{
    if (failed(parser.parseOptionalLParen()))
        return parseSelectedOperand(parser, group);
    if (failed(parseSelectedOperand(parser, group))) return failure();
    while (succeeded(parser.parseOptionalComma()))
        if (failed(parseSelectedOperand(parser, group))) return failure();
    return parser.parseRParen();
}

static ArrayAttr getAccesses(Builder &builder, ArrayRef<Attribute> accesses)
{
    if (llvm::all_of(accesses, [](Attribute access) {
            return llvm::isa<UnitAttr>(access);
        }))
        return {};
    return builder.getArrayAttr(accesses);
}

static void
printSelectedOperand(OpAsmPrinter &printer, Value operand, Attribute access)
{
    printer << operand;
    if (auto index = llvm::dyn_cast_if_present<IntegerAttr>(access))
        printer << '[' << index.getInt() << ']';
    else if (auto range = llvm::dyn_cast_if_present<RangeAttr>(access))
        printer << '[' << range.getStart() << ':' << range.getStride() << ':'
                << range.getStop() << ']';
}

static void printAccessGroup(
    OpAsmPrinter &printer,
    OperandRange operands,
    ArrayAttr accesses,
    std::optional<int64_t> index = std::nullopt)
{
    if (operands.size() > 1) printer << '(';
    llvm::interleaveComma(llvm::enumerate(operands), printer, [&](auto entry) {
        auto [i, operand] = entry;
        Attribute access = accesses ? accesses[i] : Attribute();
        if (index)
            printer << operand << '[' << *index << ']';
        else
            printSelectedOperand(printer, operand, access);
    });
    if (operands.size() > 1) printer << ')';
}

static ParseResult parseRegisterTypeGroups(
    OpAsmParser &parser,
    ArrayRef<SmallVectorImpl<Type>*> groups,
    ArrayRef<size_t> sizes)
{
    SmallVector<Type> types;
    if (parser.parseTypeList(types)) return failure();
    if (types.size() != llvm::accumulate(sizes, size_t(0)))
        return parser.emitError(
            parser.getNameLoc(),
            "expected one type per backing register operand");
    size_t offset = 0;
    for (auto [group, size] : llvm::zip_equal(groups, sizes)) {
        llvm::append_range(*group, ArrayRef<Type>(types).slice(offset, size));
        offset += size;
    }
    return success();
}

static void
printRegisterTypeGroups(OpAsmPrinter &printer, ArrayRef<TypeRange> groups)
{
    llvm::interleaveComma(groups, printer, [&](TypeRange types) {
        llvm::interleaveComma(types, printer);
    });
}

} // namespace

ParseResult parseRegisterAccess(
    OpAsmParser &parser,
    SmallVectorImpl<OpAsmParser::UnresolvedOperand> &operands,
    ArrayAttr &accesses,
    std::optional<int64_t> &index)
{
    ParsedAccessGroup group;
    if (failed(parseAccessGroup(parser, group))) return failure();
    llvm::append_range(operands, group.registers);
    if (group.registers.size() == 1
        && llvm::isa<IntegerAttr>(group.accesses.front()))
        index = llvm::cast<IntegerAttr>(group.accesses.front()).getInt();
    else
        accesses = getAccesses(parser.getBuilder(), group.accesses);
    return success();
}

void printRegisterAccess(
    OpAsmPrinter &printer,
    Operation*,
    OperandRange operands,
    ArrayAttr accesses,
    std::optional<int64_t> index)
{ printAccessGroup(printer, operands, accesses, index); }

ParseResult parseBarrierAccess(
    OpAsmParser &parser,
    SmallVectorImpl<OpAsmParser::UnresolvedOperand> &operands,
    ArrayAttr &accesses,
    ArrayAttr &indices)
{
    ParsedAccessGroup group;
    if (failed(parseAccessGroup(parser, group))) return failure();
    llvm::append_range(operands, group.registers);
    accesses = getAccesses(parser.getBuilder(), group.accesses);
    return success();
}

void printBarrierAccess(
    OpAsmPrinter &printer,
    Operation*,
    OperandRange operands,
    ArrayAttr accesses,
    ArrayAttr indices)
{ printAccessGroup(printer, operands, indices ? indices : accesses); }

ParseResult parseCallArguments(
    OpAsmParser &parser,
    SmallVectorImpl<OpAsmParser::UnresolvedOperand> &operands,
    ArrayAttr &accesses)
{
    ParsedAccessGroup group;
    auto parseArgument = [&] { return parseSelectedOperand(parser, group); };
    OpAsmParser::UnresolvedOperand operand;
    OptionalParseResult first = parser.parseOptionalOperand(operand);
    if (!first.has_value()) return success();
    if (failed(*first)) return failure();
    group.registers.push_back(operand);
    if (failed(parseAccessSuffix(parser, group.accesses))) return failure();
    while (succeeded(parser.parseOptionalComma()))
        if (failed(parseArgument())) return failure();
    llvm::append_range(operands, group.registers);
    accesses = getAccesses(parser.getBuilder(), group.accesses);
    return success();
}

void printCallArguments(
    OpAsmPrinter &printer,
    Operation*,
    OperandRange operands,
    ArrayAttr accesses)
{
    llvm::interleaveComma(llvm::enumerate(operands), printer, [&](auto entry) {
        auto [i, operand] = entry;
        printSelectedOperand(
            printer,
            operand,
            accesses ? accesses[i] : Attribute());
    });
}

ParseResult parseAccessAttrs(
    OpAsmParser &parser,
    NamedAttrList &attrs,
    ArrayRef<StringRef> accessNames)
{
    if (parser.parseOptionalAttrDict(attrs)) return failure();
    bool call = llvm::is_contained(accessNames, "argumentAccesses");
    for (StringRef name : accessNames)
        if (attrs.get(name))
            return parser.emitError(
                parser.getNameLoc(),
                call ? "argumentAccesses must be written using operand brackets"
                     : "access properties must be written using operand "
                       "brackets");
    if (!call
        && (attrs.get("operandSegmentSizes")
            || attrs.get("operand_segment_sizes")))
        return parser.emitError(
            parser.getNameLoc(),
            "operandSegmentSizes is inferred from register groups");
    return success();
}

void printAccessAttrs(
    OpAsmPrinter &printer,
    Operation* op,
    DictionaryAttr attrs,
    ArrayRef<StringRef> accessNames)
{
    SmallVector<StringRef> elided(accessNames);
    if (llvm::isa<GateCallOp>(op))
        elided.push_back("callee");
    else
        elided.push_back("operandSegmentSizes");
    if (llvm::isa<BarrierOp>(op)) elided.push_back("indices");
    printer.printOptionalAttrDict(attrs.getValue(), elided);
}

ParseResult parseRegisterTypes(
    OpAsmParser &parser,
    SmallVectorImpl<Type> &types0,
    SmallVectorImpl<Type> &types1,
    ArrayRef<OpAsmParser::UnresolvedOperand> operands0,
    ArrayRef<OpAsmParser::UnresolvedOperand> operands1)
{
    return parseRegisterTypeGroups(
        parser,
        {&types0, &types1},
        {operands0.size(), operands1.size()});
}

void printRegisterTypes(
    OpAsmPrinter &printer,
    Operation*,
    TypeRange types0,
    TypeRange types1,
    OperandRange,
    OperandRange)
{ printRegisterTypeGroups(printer, {types0, types1}); }

ParseResult parseRegisterTypes(
    OpAsmParser &parser,
    SmallVectorImpl<Type> &types0,
    SmallVectorImpl<Type> &types1,
    SmallVectorImpl<Type> &types2,
    ArrayRef<OpAsmParser::UnresolvedOperand> operands0,
    ArrayRef<OpAsmParser::UnresolvedOperand> operands1,
    ArrayRef<OpAsmParser::UnresolvedOperand> operands2)
{
    return parseRegisterTypeGroups(
        parser,
        {&types0, &types1, &types2},
        {operands0.size(), operands1.size(), operands2.size()});
}

void printRegisterTypes(
    OpAsmPrinter &printer,
    Operation*,
    TypeRange types0,
    TypeRange types1,
    TypeRange types2,
    OperandRange,
    OperandRange,
    OperandRange)
{ printRegisterTypeGroups(printer, {types0, types1, types2}); }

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

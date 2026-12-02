//===- QILLRAssembly.cpp - Compact assembly for register accesses
//-----------===//
//
//===----------------------------------------------------------------------===//

#include "mlir/IR/OpImplementation.h"
#include "mlir/Interfaces/FunctionImplementation.h"
#include "quantum-mlir/Dialect/QILLR/IR/QILLRAccess.h"
#include "quantum-mlir/Dialect/QILLR/IR/QILLRAttributes.h"
#include "quantum-mlir/Dialect/QILLR/IR/QILLROps.h"

#include "llvm/ADT/STLExtras.h"

namespace mlir::qillr {
namespace {

struct AccessRole {
    StringRef accesses;
    StringRef index;
};

struct ParsedAccessGroup {
    SmallVector<OpAsmParser::UnresolvedOperand> registers;
    SmallVector<Attribute> accesses;
};

// Register slices follow QASM's start:stride:stop order, with inclusive stop.
// A two-field slice uses stride one; a scalar has only one integer.
static ParseResult
parseRegisterAccess(OpAsmParser &parser, ParsedAccessGroup &group)
{
    OpAsmParser::UnresolvedOperand operand;
    if (parser.parseOperand(operand)) return failure();
    group.registers.push_back(operand);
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
    group.accesses.push_back(access);
    return success();
}

static ParseResult
parseAccessGroup(OpAsmParser &parser, ParsedAccessGroup &group)
{
    if (failed(parser.parseOptionalLParen()))
        return parseRegisterAccess(parser, group);
    if (failed(parseRegisterAccess(parser, group))) return failure();
    while (succeeded(parser.parseOptionalComma()))
        if (failed(parseRegisterAccess(parser, group))) return failure();
    return parser.parseRParen();
}

static ParseResult parseAccessOperation(
    OpAsmParser &parser,
    OperationState &result,
    ArrayRef<AccessRole> roles,
    unsigned angleCount = 0,
    bool segmented = false,
    bool deallocate = false)
{
    SmallVector<OpAsmParser::UnresolvedOperand> angles;
    if (angleCount
        && parser.parseOperandList(
            angles,
            OpAsmParser::Delimiter::Paren,
            true,
            angleCount))
        return failure();
    SmallVector<ParsedAccessGroup> groups(roles.size());
    for (auto [i, group] : llvm::enumerate(groups)) {
        if (i && parser.parseComma()) return failure();
        if (failed(parseAccessGroup(parser, group))) return failure();
    }
    if (parser.parseOptionalAttrDict(result.attributes)) return failure();
    for (const auto &role : roles)
        if (result.attributes.get(role.accesses)
            || result.attributes.get(role.index))
            return parser.emitError(
                parser.getNameLoc(),
                "access properties must be written using operand brackets");
    if (result.attributes.get("operandSegmentSizes")
        || result.attributes.get("operand_segment_sizes"))
        return parser.emitError(
            parser.getNameLoc(),
            "operandSegmentSizes is inferred from register groups");
    SmallVector<Type> types;
    if (parser.parseColonTypeList(types)) return failure();
    size_t registerCount = 0;
    for (const auto &group : groups) registerCount += group.registers.size();
    if (types.size() != registerCount)
        return parser.emitError(
            parser.getNameLoc(),
            "expected one type per backing register operand");

    NamedAttrList properties;
    SmallVector<int32_t> segments;
    unsigned typeOffset = 0;
    for (auto [group, role] : llvm::zip(groups, roles)) {
        if (deallocate
            && (group.registers.size() != 1
                || llvm::isa<RangeAttr>(group.accesses.front())))
            return parser.emitError(
                parser.getNameLoc(),
                "deallocate accepts one register with an optional scalar "
                "index");
        if (parser.resolveOperands(
                group.registers,
                ArrayRef<Type>(types).slice(typeOffset, group.registers.size()),
                parser.getNameLoc(),
                result.operands))
            return failure();
        typeOffset += group.registers.size();
        segments.push_back(group.registers.size());
        if (group.registers.size() == 1
            && llvm::isa<IntegerAttr>(group.accesses.front())
            && !role.index.empty()) {
            // Preserve the existing single-register scalar shorthand.
            int64_t index =
                llvm::cast<IntegerAttr>(group.accesses.front()).getInt();
            properties.set(
                role.index,
                parser.getBuilder().getArrayAttr(
                    {parser.getBuilder().getI64IntegerAttr(index)}));
        } else if (llvm::any_of(group.accesses, [](Attribute access) {
                       return !llvm::isa<UnitAttr>(access);
                   })) {
            properties.set(
                role.accesses,
                parser.getBuilder().getArrayAttr(group.accesses));
        }
    }
    if (angleCount
        && parser.resolveOperands(
            angles,
            parser.getBuilder().getF64Type(),
            result.operands))
        return failure();
    if (segmented) {
        segments.append(angleCount, 1);
        properties.set(
            "operandSegmentSizes",
            parser.getBuilder().getDenseI32ArrayAttr(segments));
    }
    result.propertiesAttr = properties.getDictionary(parser.getContext());
    return success();
}

static void printAccessOperation(
    OpAsmPrinter &printer,
    Operation* op,
    unsigned angleCount = 0,
    bool deallocate = false)
{
    SmallVector<RegisterOperandGroup> groups = getRegisterOperandGroups(op);
    if (deallocate) {
        auto release = llvm::cast<DeallocateOp>(op);
        groups.push_back(
            {release.getInput(), {}, release.getIndex(), "", "index"});
    }
    if (angleCount) {
        printer << '(';
        printer.printOperands(op->getOperands().take_back(angleCount));
        printer << ')';
    }
    printer << ' ';
    SmallVector<StringRef> elided{"operandSegmentSizes"};
    SmallVector<Type> types;
    llvm::interleaveComma(
        groups,
        printer,
        [&](const RegisterOperandGroup &group) {
            ArrayAttr accesses = group.accesses;
            if (auto barrier = llvm::dyn_cast<BarrierOp>(op)) {
                if (barrier.getIndices()) accesses = *barrier.getIndices();
                elided.push_back("indices");
            }
            if (group.registers.size() > 1) printer << '(';
            llvm::interleaveComma(
                llvm::enumerate(group.registers),
                printer,
                [&](auto entry) {
                    auto [position, reg] = entry;
                    printer << reg;
                    types.push_back(reg.getType());
                    Attribute access =
                        accesses ? accesses[position] : Attribute();
                    if (group.legacyIndex)
                        printer << '[' << *group.legacyIndex << ']';
                    else if (
                        auto index =
                            llvm::dyn_cast_if_present<IntegerAttr>(access))
                        printer << '[' << index.getInt() << ']';
                    else if (
                        auto range =
                            llvm::dyn_cast_if_present<RangeAttr>(access))
                        printer << '[' << range.getStart() << ':'
                                << range.getStride() << ':' << range.getStop()
                                << ']';
                });
            if (group.registers.size() > 1) printer << ')';
            if (!group.accessName.empty()) elided.push_back(group.accessName);
            if (!group.indexName.empty()) elided.push_back(group.indexName);
        });
    printer.printOptionalAttrDict(op->getAttrs(), elided);
    printer << " : ";
    llvm::interleaveComma(types, printer);
}

} // namespace

ParseResult HOp::parse(OpAsmParser &parser, OperationState &result)
{
    return parseAccessOperation(
        parser,
        result,
        {
            {"inputAccesses", "index"}
    },
        0,
        false,
        false);
}
void HOp::print(OpAsmPrinter &printer)
{ printAccessOperation(printer, *this, 0, false); }

ParseResult XOp::parse(OpAsmParser &parser, OperationState &result)
{
    return parseAccessOperation(
        parser,
        result,
        {
            {"inputAccesses", "index"}
    },
        0,
        false,
        false);
}
void XOp::print(OpAsmPrinter &printer)
{ printAccessOperation(printer, *this, 0, false); }

ParseResult ZOp::parse(OpAsmParser &parser, OperationState &result)
{
    return parseAccessOperation(
        parser,
        result,
        {
            {"inputAccesses", "index"}
    },
        0,
        false,
        false);
}
void ZOp::print(OpAsmPrinter &printer)
{ printAccessOperation(printer, *this, 0, false); }

ParseResult YOp::parse(OpAsmParser &parser, OperationState &result)
{
    return parseAccessOperation(
        parser,
        result,
        {
            {"inputAccesses", "index"}
    },
        0,
        false,
        false);
}
void YOp::print(OpAsmPrinter &printer)
{ printAccessOperation(printer, *this, 0, false); }

ParseResult SOp::parse(OpAsmParser &parser, OperationState &result)
{
    return parseAccessOperation(
        parser,
        result,
        {
            {"inputAccesses", "index"}
    },
        0,
        false,
        false);
}
void SOp::print(OpAsmPrinter &printer)
{ printAccessOperation(printer, *this, 0, false); }

ParseResult SXOp::parse(OpAsmParser &parser, OperationState &result)
{
    return parseAccessOperation(
        parser,
        result,
        {
            {"inputAccesses", "index"}
    },
        0,
        false,
        false);
}
void SXOp::print(OpAsmPrinter &printer)
{ printAccessOperation(printer, *this, 0, false); }

ParseResult SdgOp::parse(OpAsmParser &parser, OperationState &result)
{
    return parseAccessOperation(
        parser,
        result,
        {
            {"inputAccesses", "index"}
    },
        0,
        false,
        false);
}
void SdgOp::print(OpAsmPrinter &printer)
{ printAccessOperation(printer, *this, 0, false); }

ParseResult TOp::parse(OpAsmParser &parser, OperationState &result)
{
    return parseAccessOperation(
        parser,
        result,
        {
            {"inputAccesses", "index"}
    },
        0,
        false,
        false);
}
void TOp::print(OpAsmPrinter &printer)
{ printAccessOperation(printer, *this, 0, false); }

ParseResult TdgOp::parse(OpAsmParser &parser, OperationState &result)
{
    return parseAccessOperation(
        parser,
        result,
        {
            {"inputAccesses", "index"}
    },
        0,
        false,
        false);
}
void TdgOp::print(OpAsmPrinter &printer)
{ printAccessOperation(printer, *this, 0, false); }

ParseResult IdOp::parse(OpAsmParser &parser, OperationState &result)
{
    return parseAccessOperation(
        parser,
        result,
        {
            {"inputAccesses", "index"}
    },
        0,
        false,
        false);
}
void IdOp::print(OpAsmPrinter &printer)
{ printAccessOperation(printer, *this, 0, false); }

ParseResult CNOTOp::parse(OpAsmParser &parser, OperationState &result)
{
    return parseAccessOperation(
        parser,
        result,
        {
            {"controlAccesses", "controlIndex"},
            { "targetAccesses",  "targetIndex"}
    },
        0,
        true,
        false);
}
void CNOTOp::print(OpAsmPrinter &printer)
{ printAccessOperation(printer, *this, 0, false); }

ParseResult CZOp::parse(OpAsmParser &parser, OperationState &result)
{
    return parseAccessOperation(
        parser,
        result,
        {
            {"controlAccesses", "controlIndex"},
            { "targetAccesses",  "targetIndex"}
    },
        0,
        true,
        false);
}
void CZOp::print(OpAsmPrinter &printer)
{ printAccessOperation(printer, *this, 0, false); }

ParseResult SwapOp::parse(OpAsmParser &parser, OperationState &result)
{
    return parseAccessOperation(
        parser,
        result,
        {
            {"lhsAccesses", "lhsIndex"},
            {"rhsAccesses", "rhsIndex"}
    },
        0,
        true,
        false);
}
void SwapOp::print(OpAsmPrinter &printer)
{ printAccessOperation(printer, *this, 0, false); }

ParseResult RxOp::parse(OpAsmParser &parser, OperationState &result)
{
    return parseAccessOperation(
        parser,
        result,
        {
            {"inputAccesses", "index"}
    },
        1,
        false,
        false);
}
void RxOp::print(OpAsmPrinter &printer)
{ printAccessOperation(printer, *this, 1, false); }

ParseResult RzOp::parse(OpAsmParser &parser, OperationState &result)
{
    return parseAccessOperation(
        parser,
        result,
        {
            {"inputAccesses", "index"}
    },
        1,
        false,
        false);
}
void RzOp::print(OpAsmPrinter &printer)
{ printAccessOperation(printer, *this, 1, false); }

ParseResult RyOp::parse(OpAsmParser &parser, OperationState &result)
{
    return parseAccessOperation(
        parser,
        result,
        {
            {"inputAccesses", "index"}
    },
        1,
        false,
        false);
}
void RyOp::print(OpAsmPrinter &printer)
{ printAccessOperation(printer, *this, 1, false); }

ParseResult PhaseOp::parse(OpAsmParser &parser, OperationState &result)
{
    return parseAccessOperation(
        parser,
        result,
        {
            {"inputAccesses", "index"}
    },
        1,
        false,
        false);
}
void PhaseOp::print(OpAsmPrinter &printer)
{ printAccessOperation(printer, *this, 1, false); }

ParseResult U3Op::parse(OpAsmParser &parser, OperationState &result)
{
    return parseAccessOperation(
        parser,
        result,
        {
            {"inputAccesses", "index"}
    },
        3,
        false,
        false);
}
void U3Op::print(OpAsmPrinter &printer)
{ printAccessOperation(printer, *this, 3, false); }

ParseResult U2Op::parse(OpAsmParser &parser, OperationState &result)
{
    return parseAccessOperation(
        parser,
        result,
        {
            {"inputAccesses", "index"}
    },
        2,
        false,
        false);
}
void U2Op::print(OpAsmPrinter &printer)
{ printAccessOperation(printer, *this, 2, false); }

ParseResult U1Op::parse(OpAsmParser &parser, OperationState &result)
{
    return parseAccessOperation(
        parser,
        result,
        {
            {"inputAccesses", "index"}
    },
        1,
        false,
        false);
}
void U1Op::print(OpAsmPrinter &printer)
{ printAccessOperation(printer, *this, 1, false); }

ParseResult CRzOp::parse(OpAsmParser &parser, OperationState &result)
{
    return parseAccessOperation(
        parser,
        result,
        {
            {"controlAccesses", "controlIndex"},
            { "targetAccesses",  "targetIndex"}
    },
        1,
        true,
        false);
}
void CRzOp::print(OpAsmPrinter &printer)
{ printAccessOperation(printer, *this, 1, false); }

ParseResult CRyOp::parse(OpAsmParser &parser, OperationState &result)
{
    return parseAccessOperation(
        parser,
        result,
        {
            {"controlAccesses", "controlIndex"},
            { "targetAccesses",  "targetIndex"}
    },
        1,
        true,
        false);
}
void CRyOp::print(OpAsmPrinter &printer)
{ printAccessOperation(printer, *this, 1, false); }

ParseResult CU1Op::parse(OpAsmParser &parser, OperationState &result)
{
    return parseAccessOperation(
        parser,
        result,
        {
            {"controlAccesses", "controlIndex"},
            { "targetAccesses",  "targetIndex"}
    },
        1,
        true,
        false);
}
void CU1Op::print(OpAsmPrinter &printer)
{ printAccessOperation(printer, *this, 1, false); }

ParseResult CCXOp::parse(OpAsmParser &parser, OperationState &result)
{
    return parseAccessOperation(
        parser,
        result,
        {
            {"control1Accesses", "control1Index"},
            {"control2Accesses", "control2Index"},
            {  "targetAccesses",   "targetIndex"}
    },
        0,
        true,
        false);
}
void CCXOp::print(OpAsmPrinter &printer)
{ printAccessOperation(printer, *this, 0, false); }

ParseResult CSwapOp::parse(OpAsmParser &parser, OperationState &result)
{
    return parseAccessOperation(
        parser,
        result,
        {
            {"controlAccesses", "controlIndex"},
            {    "lhsAccesses",     "lhsIndex"},
            {    "rhsAccesses",     "rhsIndex"}
    },
        0,
        true,
        false);
}
void CSwapOp::print(OpAsmPrinter &printer)
{ printAccessOperation(printer, *this, 0, false); }

ParseResult BarrierOp::parse(OpAsmParser &parser, OperationState &result)
{
    return parseAccessOperation(
        parser,
        result,
        {
            {"inputAccesses", ""}
    },
        0,
        false,
        false);
}
void BarrierOp::print(OpAsmPrinter &printer)
{ printAccessOperation(printer, *this, 0, false); }

ParseResult MeasureOp::parse(OpAsmParser &parser, OperationState &result)
{
    return parseAccessOperation(
        parser,
        result,
        {
            { "inputAccesses",  "inputIndex"},
            {"resultAccesses", "resultIndex"}
    },
        0,
        true,
        false);
}
void MeasureOp::print(OpAsmPrinter &printer)
{ printAccessOperation(printer, *this, 0, false); }

ParseResult ResetOp::parse(OpAsmParser &parser, OperationState &result)
{
    return parseAccessOperation(
        parser,
        result,
        {
            {"inputAccesses", "index"}
    },
        0,
        false,
        false);
}
void ResetOp::print(OpAsmPrinter &printer)
{ printAccessOperation(printer, *this, 0, false); }

ParseResult DeallocateOp::parse(OpAsmParser &parser, OperationState &result)
{
    return parseAccessOperation(
        parser,
        result,
        {
            {"inputAccesses", "index"}
    },
        0,
        false,
        false);
}
void DeallocateOp::print(OpAsmPrinter &printer)
{ printAccessOperation(printer, *this, 0, false); }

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

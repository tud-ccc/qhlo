/// Implements the QILLR dialect ops.
///
/// @file
/// @author     Lars Schütze (lars.schuetze@tu-dresden.de)

#include "quantum-mlir/Dialect/QILLR/IR/QILLROps.h"

#include "mlir/IR/Builders.h"
#include "mlir/IR/BuiltinTypes.h"
#include "mlir/IR/OpDefinition.h"
#include "mlir/IR/Operation.h"
#include "mlir/IR/TypeUtilities.h"
#include "mlir/Interfaces/FunctionImplementation.h"
#include "mlir/Transforms/InliningUtils.h"
#include "quantum-mlir/Dialect/QILLR/IR/QILLRAccess.h"
#include "quantum-mlir/Dialect/QILLR/IR/QILLRAssembly.h"
#include "quantum-mlir/Dialect/QILLR/IR/QILLRBase.h"

#include <llvm/IR/PassManager.h>
#include <llvm/Support/LogicalResult.h>
#include <mlir/Transforms/DialectConversion.h>

#define DEBUG_TYPE "qillr-ops"

using namespace mlir;
using namespace mlir::qillr;

//===- Generated implementation -------------------------------------------===//

#define GET_OP_CLASSES
#include "quantum-mlir/Dialect/QILLR/IR/QILLROps.cpp.inc"

//===----------------------------------------------------------------------===//
// QILLRDialect Interfaces
//===----------------------------------------------------------------------===//

namespace {
/// This class defines the interface for handling inlining with gate operations.
struct QILLRInlinerInterface : public DialectInlinerInterface {
    using DialectInlinerInterface::DialectInlinerInterface;

    //===--------------------------------------------------------------------===//
    // Analysis Hooks
    //===--------------------------------------------------------------------===//

    /// Generic inlining cannot compose selected argument bindings.
    bool isLegalToInline(
        Operation* call,
        Operation* callable,
        bool wouldBeCloned) const final
    {
        auto gateCall = llvm::dyn_cast<GateCallOp>(call);
        return !gateCall || !gateCall.getArgumentAccessesAttr()
               || llvm::all_of(
                   gateCall.getArgumentAccessesAttr(),
                   [](Attribute access) {
                       return llvm::isa<UnitAttr>(access);
                   });
    }

    /// All operations can be inlined.
    bool isLegalToInline(Operation*, Region*, bool, IRMapping &) const final
    { return true; }

    /// All gate bodies can be inlined.
    bool isLegalToInline(Region*, Region*, bool, IRMapping &) const final
    { return true; }

    //===--------------------------------------------------------------------===//
    // Transformation Hooks
    //===--------------------------------------------------------------------===//

    /// Handle the given inlined terminator by replacing it with a new operation
    /// as necessary.
    void handleTerminator(Operation* op, Block* newDest) const final
    {
        auto returnOp = llvm::dyn_cast<qillr::ReturnOp>(op);
        if (!returnOp) return;

        op->erase();
    };

    /// Handle the given inlined terminator by replacing its operands
    void handleTerminator(Operation* op, ValueRange valuesToRepl) const final
    {
        auto returnOp = llvm::dyn_cast<qillr::ReturnOp>(op);
        if (!returnOp) return;
    };
};
} // namespace

//===----------------------------------------------------------------------===//
// QILLRDialect Operations
//===----------------------------------------------------------------------===//

//=----------------------------------------------------------------------===//
// GateCallOp
//===----------------------------------------------------------------------===//

LogicalResult GateCallOp::verifySymbolUses(SymbolTableCollection &symbolTable)
{
    auto gateNameAttr = (*this)->getAttrOfType<FlatSymbolRefAttr>("callee");
    if (!gateNameAttr)
        return emitOpError("requires a 'callee' symbol reference attribute");

    GateOp gate =
        symbolTable.lookupNearestSymbolFrom<GateOp>(*this, gateNameAttr);
    if (!gate)
        return emitOpError() << "'" << gateNameAttr.getValue()
                             << "' does not reference a valid function";

    auto inputs = gate.getFunctionType().getInputs();
    if (getNumOperands() != inputs.size())
        return emitOpError("operand count does not match the gate signature");
    auto accesses = getArgumentAccessesAttr();
    if (accesses && accesses.size() != getNumOperands())
        return emitOpError("argumentAccesses must have one entry per operand");
    for (auto [i, operand, input] : llvm::enumerate(getOperands(), inputs)) {
        Attribute access = accesses ? accesses[i] : Attribute();
        if (auto formal = llvm::dyn_cast<QRegType>(input)) {
            if (!llvm::isa<QRegType>(operand.getType()))
                return emitOpError()
                       << "argument " << i << " requires a quantum register";
            auto resolved = resolveRegisterAccess(
                *this,
                {getOperands().slice(i, 1),
                 access ? ArrayAttr::get(getContext(), {access}) : ArrayAttr(),
                 std::nullopt,
                 "argumentAccesses",
                 ""});
            if (failed(resolved)) return failure();
            if (resolved->count != uint64_t(formal.getSize()))
                return emitOpError() << "argument " << i
                                     << " selected extent does not match the "
                                        "gate formal extent "
                                     << formal.getSize();
        } else {
            if (access && !llvm::isa<UnitAttr>(access))
                return emitOpError(
                    "only quantum register arguments may have selections");
            if (operand.getType() != input)
                return emitOpError(
                    "operand types do not match the gate signature");
        }
    }

    return success();
}

// QILLR gates do not return values
FunctionType GateCallOp::getCalleeType()
{
    SmallVector<Type> inputs(getOperandTypes());
    if (auto accesses = getArgumentAccessesAttr()) {
        for (auto [type, access] : llvm::zip_equal(inputs, accesses)) {
            if (!llvm::isa<QRegType>(type)) continue;
            if (llvm::isa<IntegerAttr>(access))
                type = QRegType::get(getContext(), 1);
            else if (auto range = llvm::dyn_cast<RangeAttr>(access))
                type = QRegType::get(getContext(), range.getNumElements());
        }
    }
    return FunctionType::get(getContext(), inputs, {});
}

LogicalResult GateOp::verify()
{
    if (getFunctionType().getNumResults() != 0)
        return emitOpError("QILLR gates must have a void signature");
    return success();
}

//===----------------------------------------------------------------------===//
// GateOp
//===----------------------------------------------------------------------===//

GateOp GateOp::create(
    Location location,
    StringRef name,
    FunctionType type,
    ArrayRef<NamedAttribute> attrs)
{
    OpBuilder builder(location->getContext());
    OperationState state(location, getOperationName());
    GateOp::build(builder, state, name, type, attrs);
    return cast<GateOp>(Operation::create(state));
}

void GateOp::build(
    OpBuilder &builder,
    OperationState &state,
    StringRef name,
    FunctionType type,
    ArrayRef<NamedAttribute> attrs,
    ArrayRef<DictionaryAttr> argAttrs)
{
    state.addAttribute(
        SymbolTable::getSymbolAttrName(),
        builder.getStringAttr(name));
    state.addAttribute(
        getFunctionTypeAttrName(state.name),
        TypeAttr::get(type));
    state.attributes.append(attrs.begin(), attrs.end());
    state.addRegion();

    if (argAttrs.empty()) return;
    assert(type.getNumInputs() == argAttrs.size());
    // call_interface_impl
    call_interface_impl::addArgAndResultAttrs(
        builder,
        state,
        argAttrs,
        /*resultAttrs=*/{},
        getArgAttrsAttrName(state.name),
        getResAttrsAttrName(state.name));
}

void QILLRDialect::registerOps()
{
    addOperations<
#define GET_OP_LIST
#include "quantum-mlir/Dialect/QILLR/IR/QILLROps.cpp.inc"
        >();
    addInterfaces<QILLRInlinerInterface>();
}

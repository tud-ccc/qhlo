//===- StatePromotionUtils.cpp - Shared QILLR lifting utilities -----------===//
#include "quantum-mlir/Conversion/QILLRToQuantum/StatePromotionUtils.h"

#include "mlir/Dialect/Func/IR/FuncOps.h"
#include "mlir/Transforms/DialectConversion.h"
#include "quantum-mlir/Dialect/QILLR/IR/QILLROps.h"
#include "quantum-mlir/Dialect/QPU/IR/QPUOps.h"
#include "quantum-mlir/Dialect/Quantum/IR/QuantumOps.h"

#include "llvm/ADT/STLExtras.h"

namespace mlir::qillr {
static bool isReference(Type type) { return isa<qillr::QRegType>(type); }

static bool hasClassicalSignature(FunctionType type)
{
    return llvm::none_of(type.getInputs(), isReference)
           && llvm::none_of(type.getResults(), isReference);
}

/// State accesses remain local to one straight-line construction environment.
static bool isSupportedScope(Operation* op)
{
    Operation* parent = op->getParentOp();
    if (isa<state_promotion::StateRegionOpInterface,
            quantum::GateOp,
            quantum::CtrlOp>(parent))
        return op->getParentRegion()->hasOneBlock();
    if (auto function = dyn_cast<func::FuncOp>(parent))
        return function.getBody().hasOneBlock()
               && hasClassicalSignature(function.getFunctionType());
    if (auto circuit = dyn_cast<qpu::CircuitOp>(parent))
        return circuit.getBody().hasOneBlock()
               && hasClassicalSignature(circuit.getFunctionType());
    return false;
}

StringRef getScopeUnsupportedReason(Operation* op)
{
    if (!isSupportedScope(op))
        return "requires a straight-line function or circuit body";
    return {};
}

bool hasLegalStatePromotionTypes(Operation* op)
{
    if (llvm::any_of(op->getOperandTypes(), isReference)
        || llvm::any_of(op->getResultTypes(), isReference))
        return false;
    for (Region &region : op->getRegions())
        for (Block &block : region)
            if (llvm::any_of(block.getArgumentTypes(), isReference))
                return false;
    if (auto function = dyn_cast<func::FuncOp>(op))
        return hasClassicalSignature(function.getFunctionType());
    if (auto circuit = dyn_cast<qpu::CircuitOp>(op))
        return hasClassicalSignature(circuit.getFunctionType());
    return !isa<UnrealizedConversionCastOp>(op);
}

SmallVector<Value> getQuantumOperands(Operation* op)
{
    SmallVector<Value> references;
    for (Value operand : op->getOperands())
        if (isa<QRegType>(operand.getType())) references.push_back(operand);
    return references;
}

SmallVector<state_promotion::StateAccess> getQuantumStateAccesses(Operation* op)
{
    return llvm::map_to_vector(getQuantumOperands(op), [](Value reference) {
        return state_promotion::StateAccess{
            reference,
            state_promotion::StateAccessKind::Transition};
    });
}

/// All state consumers have been converted. Reverse block order erases the
/// remaining SSA reference DAG from users to definitions, including owned
/// roots. Nested region rewrites have already cleaned their own bodies.
void cleanupQuantumStateRegions(
    Operation* converted,
    ConversionPatternRewriter &rewriter)
{
    for (Region &region : converted->getRegions()) {
        if (region.empty()) continue;
        Block &body = region.front();
        for (Operation &op : llvm::make_early_inc_range(llvm::reverse(body))) {
            if (!isa<
                    state_promotion::StateRootOpInterface,
                    state_promotion::StateReferenceOpInterface>(op))
                continue;
            assert(
                op.use_empty()
                && "source reference still has unconverted users");
            rewriter.eraseOp(&op);
        }
        TypeConverter::SignatureConversion signature(body.getNumArguments());
        for (BlockArgument argument : body.getArguments()) {
            if (isa<QRegType>(argument.getType())) {
                assert(
                    argument.use_empty()
                    && "borrowed reference still has users");
                continue;
            }
            signature.addInputs(
                argument.getArgNumber(),
                ArrayRef<Type>{argument.getType()});
        }
        rewriter.applySignatureConversion(&body, signature);
    }
}

} // namespace mlir::qillr

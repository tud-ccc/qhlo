/// Native phase exponents and gate construction.

#include "quantum-mlir/Dialect/Quantum/Interfaces/NativePhaseOpInterface.h"

#include "quantum-mlir/Dialect/Quantum/IR/QuantumOps.h"
#include "quantum-mlir/Dialect/Quantum/Interfaces/NativePhaseOpInterface.cpp.inc"

namespace mlir::quantum {

llvm::APInt TOp::getExponent() { return llvm::APInt(3, 1); }
llvm::APInt TdgOp::getExponent() { return llvm::APInt(3, 7); }
llvm::APInt SOp::getExponent() { return llvm::APInt(3, 2); }
llvm::APInt SdgOp::getExponent() { return llvm::APInt(3, 6); }

Value createNativePhase(
    OpBuilder &builder,
    Location loc,
    Value qubits,
    const llvm::APInt &exponent)
{
    auto remaining = exponent.zextOrTrunc(3);
    bool inverse = remaining.ugt(4);
    if (inverse) remaining.negate();
    while (remaining.uge(2)) {
        if (inverse)
            qubits = SdgOp::create(builder, loc, qubits);
        else
            qubits = SOp::create(builder, loc, qubits);
        remaining -= 2;
    }
    if (remaining.isZero()) return qubits;
    if (inverse) return TdgOp::create(builder, loc, qubits);
    return TOp::create(builder, loc, qubits);
}

} // namespace mlir::quantum

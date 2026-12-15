//===---- NativeQuantumGate.cpp - Shared native QASM gates --------------===//
//
// @author  Lars Schütze (lars.schuetze@tu-dresden.de)
//===----------------------------------------------------------------------===//

#include "qasm/codegen/NativeQuantumGate.h"

#include <llvm/ADT/StringSwitch.h>

namespace quantum::frontend {

std::optional<NativeGateSpec> lookupNativeQuantumGate(llvm::StringRef name)
{
    return llvm::StringSwitch<std::optional<NativeGateSpec>>(name)
        // Unary operations
        .Case("x", NativeGateSpec{QuantumNativeGate::X, 1, 0})
        .Case("y", NativeGateSpec{QuantumNativeGate::Y, 1, 0})
        .Case("z", NativeGateSpec{QuantumNativeGate::Z, 1, 0})
        .Case("h", NativeGateSpec{QuantumNativeGate::H, 1, 0})
        .Cases({"p", "phase"}, NativeGateSpec{QuantumNativeGate::P, 1, 1})
        .Case("s", NativeGateSpec{QuantumNativeGate::S, 1, 0})
        .Case("sx", NativeGateSpec{QuantumNativeGate::SX, 1, 0})
        .Case("sdg", NativeGateSpec{QuantumNativeGate::Sdg, 1, 0})
        .Case("t", NativeGateSpec{QuantumNativeGate::T, 1, 0})
        .Case("tdg", NativeGateSpec{QuantumNativeGate::Tdg, 1, 0})
        // Unary operations with operand
        .Case("rx", NativeGateSpec{QuantumNativeGate::RX, 1, 1})
        .Case("ry", NativeGateSpec{QuantumNativeGate::RY, 1, 1})
        .Case("rz", NativeGateSpec{QuantumNativeGate::RZ, 1, 1})
        // Controlled gates (2 qubits)
        .Case("cz", NativeGateSpec{QuantumNativeGate::CZ, 2, 0})
        .Cases({"cx", "CX"}, NativeGateSpec{QuantumNativeGate::CX, 2, 0})
        .Case("swap", NativeGateSpec{QuantumNativeGate::SWAP, 2, 0})
        // Controlled rotations
        .Case("crz", NativeGateSpec{QuantumNativeGate::CRZ, 2, 1})
        .Case("cry", NativeGateSpec{QuantumNativeGate::CRY, 2, 1})
        .Cases({"cu1", "cp"}, NativeGateSpec{QuantumNativeGate::CU1, 2, 1})
        // 3 Qubit gates
        .Case("ccx", NativeGateSpec{QuantumNativeGate::CCX, 3, 0})
        .Case("cswap", NativeGateSpec{QuantumNativeGate::CSWAP, 3, 0})
        // U gates
        .Case("u1", NativeGateSpec{QuantumNativeGate::U1, 1, 1})
        .Case("u2", NativeGateSpec{QuantumNativeGate::U2, 1, 2})
        .Case("u3", NativeGateSpec{QuantumNativeGate::U3, 1, 3})
        .Cases({"u", "U"}, NativeGateSpec{QuantumNativeGate::U3, 1, 3})
        .Default(std::nullopt);
}

} // namespace quantum::frontend

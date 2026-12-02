// RUN: quantum-opt %s | FileCheck %s

func.func @main() {
  // Allocate qubits and results.
  %q0 = "qillr.alloc" () : () -> (!qillr.qreg<1>)
// CHECK: %[[Q0:.+]] = "qillr.alloc"() : () -> !qillr.qreg<1>

  %q1 = "qillr.alloc" () : () -> (!qillr.qreg<1>)
// CHECK: %[[Q1:.+]] = "qillr.alloc"() : () -> !qillr.qreg<1>

  %q2 = "qillr.alloc" () : () -> (!qillr.qreg<1>)
// CHECK: %[[Q2:.+]] = "qillr.alloc"() : () -> !qillr.qreg<1>

  %r0 = "qillr.ralloc" () : () -> (!qillr.rreg<1>)
// CHECK: %[[R0:.+]] = "qillr.ralloc"() : () -> !qillr.rreg<1>

  %r1 = "qillr.ralloc" () : () -> (!qillr.rreg<1>)
// CHECK: %[[R1:.+]] = "qillr.ralloc"() : () -> !qillr.rreg<1>

  %r2 = "qillr.ralloc" () : () -> (!qillr.rreg<1>)
// CHECK: %[[R2:.+]] = "qillr.ralloc"() : () -> !qillr.rreg<1>

  // Create constants for rotation angles.
  %c1 = arith.constant 0.34  : f64
// CHECK: %[[C1:.+]] = arith.constant 3.400000e-01 : f64

  %c2 = arith.constant 0.735 : f64
// CHECK: %[[C2:.+]] = arith.constant 7.350000e-01 : f64

  %c3 = arith.constant 0.23  : f64
// CHECK: %[[C3:.+]] = arith.constant 2.300000e-01 : f64

  // Single-qubit Pauli & Hadamard gates
  "qillr.X"(%q0)   : (!qillr.qreg<1>) -> ()
// CHECK: "qillr.X"(%[[Q0]]) <{index = []}> : (!qillr.qreg<1>) -> ()

  "qillr.Y"(%q0)   : (!qillr.qreg<1>) -> ()
// CHECK: "qillr.Y"(%[[Q0]]) <{index = []}> : (!qillr.qreg<1>) -> ()

  "qillr.Z"(%q0)   : (!qillr.qreg<1>) -> ()
// CHECK: "qillr.Z"(%[[Q0]]) <{index = []}> : (!qillr.qreg<1>) -> ()

  "qillr.H"(%q0)   : (!qillr.qreg<1>) -> ()
// CHECK: "qillr.H"(%[[Q0]]) <{index = []}> : (!qillr.qreg<1>) -> ()

  // Rotation gates
  "qillr.Rx"(%q0, %c1) : (!qillr.qreg<1>, f64) -> ()
// CHECK: "qillr.Rx"(%[[Q0]], %[[C1]]) <{index = []}> : (!qillr.qreg<1>, f64) -> ()

  "qillr.Ry"(%q0, %c2) : (!qillr.qreg<1>, f64) -> ()
// CHECK: "qillr.Ry"(%[[Q0]], %[[C2]]) <{index = []}> : (!qillr.qreg<1>, f64) -> ()

  "qillr.Rz"(%q0, %c3) : (!qillr.qreg<1>, f64) -> ()
// CHECK: "qillr.Rz"(%[[Q0]], %[[C3]]) <{index = []}> : (!qillr.qreg<1>, f64) -> ()

  // Parameterized single-qubit gates
  "qillr.U1"(%q0, %c1)              : (!qillr.qreg<1>, f64) -> ()
// CHECK: "qillr.U1"(%[[Q0]], %[[C1]]) <{index = []}> : (!qillr.qreg<1>, f64) -> ()

  "qillr.U2"(%q0, %c2, %c3)         : (!qillr.qreg<1>, f64, f64) -> ()
// CHECK: "qillr.U2"(%[[Q0]], %[[C2]], %[[C3]]) <{index = []}> : (!qillr.qreg<1>, f64, f64) -> ()

  "qillr.U3" (%q0, %c1, %c2, %c3)    : (!qillr.qreg<1>, f64, f64, f64) -> ()
// CHECK: "qillr.U3"(%[[Q0]], %[[C1]], %[[C2]], %[[C3]]) <{index = []}> : (!qillr.qreg<1>, f64, f64, f64) -> ()

  // Controlled and multi-qubit gates
  "qillr.CNOT"(%q0, %q1) <{operandSegmentSizes = array<i32: 1, 1>}>            : (!qillr.qreg<1>, !qillr.qreg<1>) -> ()
// CHECK: "qillr.CNOT"(%[[Q0]], %[[Q1]]) <{controlIndex = [], operandSegmentSizes = array<i32: 1, 1>, targetIndex = []}> : (!qillr.qreg<1>, !qillr.qreg<1>) -> ()

  "qillr.CRz"(%q0, %q1, %c1) <{operandSegmentSizes = array<i32: 1, 1, 1>}>        : (!qillr.qreg<1>, !qillr.qreg<1>, f64) -> ()
// CHECK: "qillr.CRz"(%[[Q0]], %[[Q1]], %[[C1]]) <{controlIndex = [], operandSegmentSizes = array<i32: 1, 1, 1>, targetIndex = []}> : (!qillr.qreg<1>, !qillr.qreg<1>, f64) -> ()

  "qillr.CRy"(%q0, %q1, %c2) <{operandSegmentSizes = array<i32: 1, 1, 1>}>        : (!qillr.qreg<1>, !qillr.qreg<1>, f64) -> ()
// CHECK: "qillr.CRy"(%[[Q0]], %[[Q1]], %[[C2]]) <{controlIndex = [], operandSegmentSizes = array<i32: 1, 1, 1>, targetIndex = []}> : (!qillr.qreg<1>, !qillr.qreg<1>, f64) -> ()

  "qillr.CCX"(%q0, %q1, %q2) <{operandSegmentSizes = array<i32: 1, 1, 1>}>        : (!qillr.qreg<1>, !qillr.qreg<1>, !qillr.qreg<1>) -> ()
// CHECK: "qillr.CCX"(%[[Q0]], %[[Q1]], %[[Q2]]) <{control1Index = [], control2Index = [], operandSegmentSizes = array<i32: 1, 1, 1>, targetIndex = []}> : (!qillr.qreg<1>, !qillr.qreg<1>, !qillr.qreg<1>) -> ()

  // Phase gates
  "qillr.S"(%q0)                    : (!qillr.qreg<1>) -> ()
// CHECK: "qillr.S"(%[[Q0]]) <{index = []}> : (!qillr.qreg<1>) -> ()

  "qillr.Sdg"(%q0)                  : (!qillr.qreg<1>) -> ()
// CHECK: "qillr.Sdg"(%[[Q0]]) <{index = []}> : (!qillr.qreg<1>) -> ()

  "qillr.T"(%q0)                    : (!qillr.qreg<1>) -> ()
// CHECK: "qillr.T"(%[[Q0]]) <{index = []}> : (!qillr.qreg<1>) -> ()

  "qillr.Tdg"(%q0)                  : (!qillr.qreg<1>) -> ()
// CHECK: "qillr.Tdg"(%[[Q0]]) <{index = []}> : (!qillr.qreg<1>) -> ()

  // Swap
  "qillr.swap"(%q0, %q1) <{operandSegmentSizes = array<i32: 1, 1>}>            : (!qillr.qreg<1>, !qillr.qreg<1>) -> ()
// CHECK: "qillr.swap"(%[[Q0]], %[[Q1]]) <{lhsIndex = [], operandSegmentSizes = array<i32: 1, 1>, rhsIndex = []}> : (!qillr.qreg<1>, !qillr.qreg<1>) -> ()

  // Measurements
  "qillr.measure"(%q0, %r0) <{operandSegmentSizes = array<i32: 1, 1>}>         : (!qillr.qreg<1>, !qillr.rreg<1>) -> ()
// CHECK: "qillr.measure"(%[[Q0]], %[[R0]]) <{inputIndex = [], operandSegmentSizes = array<i32: 1, 1>, resultIndex = []}> : (!qillr.qreg<1>, !qillr.rreg<1>) -> ()
  "qillr.measure"(%q1, %r1) <{operandSegmentSizes = array<i32: 1, 1>}>         : (!qillr.qreg<1>, !qillr.rreg<1>) -> ()
// CHECK: "qillr.measure"(%[[Q1]], %[[R1]]) <{inputIndex = [], operandSegmentSizes = array<i32: 1, 1>, resultIndex = []}> : (!qillr.qreg<1>, !qillr.rreg<1>) -> ()
  "qillr.measure"(%q2, %r2) <{operandSegmentSizes = array<i32: 1, 1>}>         : (!qillr.qreg<1>, !qillr.rreg<1>) -> ()
// CHECK: "qillr.measure"(%[[Q2]], %[[R2]]) <{inputIndex = [], operandSegmentSizes = array<i32: 1, 1>, resultIndex = []}> : (!qillr.qreg<1>, !qillr.rreg<1>) -> ()

  %m0 = "qpu.to_bits"(%r0) : (!qillr.rreg<1>) -> tensor<1xi1>
// CHECK: %[[M0:.+]] = "qpu.to_bits"(%[[R0]]) : (!qillr.rreg<1>) -> tensor<1xi1>

  // Reset
  "qillr.reset"(%q0)                : (!qillr.qreg<1>) -> ()
// CHECK: "qillr.reset"(%[[Q0]]) <{index = []}> : (!qillr.qreg<1>) -> ()

  return
}

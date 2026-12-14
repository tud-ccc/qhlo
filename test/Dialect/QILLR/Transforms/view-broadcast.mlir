// RUN: quantum-opt %s | quantum-opt | FileCheck %s

// CHECK-LABEL: @singleton_views(
// CHECK-SAME: %[[Q:[^:]+]]: !qillr.qreg<4>, %[[T:[^:]+]]: !qillr.qreg<3>
func.func @singleton_views(%q: !qillr.qreg<4>, %t: !qillr.qreg<3>) {
  // CHECK: %[[ONE:.*]] = qillr.subview %[[Q]][2] : !qillr.qreg<4> -> !qillr.qreg<1>
  %one = qillr.subview %q[2] : !qillr.qreg<4> -> !qillr.qreg<1>
  // CHECK: qillr.CNOT %[[ONE]], %[[T]] : !qillr.qreg<1>, !qillr.qreg<3>
  qillr.CNOT %one, %t : !qillr.qreg<1>, !qillr.qreg<3>
  return
}

// Overlapping sets are legal when each lane operates on different qubits.
// CHECK-LABEL: @swapped_lanes(
// CHECK-SAME: %[[Q:[^:]+]]: !qillr.qreg<2>
func.func @swapped_lanes(%q: !qillr.qreg<2>) {
  // CHECK: %[[REV:.*]] = qillr.subview %[[Q]][1] [0] [-1] : !qillr.qreg<2> -> !qillr.qreg<2>
  %reverse = qillr.subview %q[1] [0] [-1] : !qillr.qreg<2> -> !qillr.qreg<2>
  // CHECK: qillr.CNOT %[[Q]], %[[REV]] : !qillr.qreg<2>, !qillr.qreg<2>
  qillr.CNOT %q, %reverse : !qillr.qreg<2>, !qillr.qreg<2>
  %one = qillr.subview %q[0] : !qillr.qreg<2> -> !qillr.qreg<1>
  // Repeated barrier operands are allowed; all are explicit.
  // CHECK: qillr.barrier %[[ONE:.*]], %[[ONE]] : !qillr.qreg<1>, !qillr.qreg<1>
  qillr.barrier %one, %one : !qillr.qreg<1>, !qillr.qreg<1>
  return
}

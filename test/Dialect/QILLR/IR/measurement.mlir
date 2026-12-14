// RUN: quantum-opt %s --split-input-file --verify-diagnostics | FileCheck %s

// CHECK-LABEL: func.func @measure(
// CHECK-SAME: %[[Q:[^:]+]]: !qillr.qreg<3>) -> !qpu.measurement<3>
func.func @measure(%q: !qillr.qreg<3>) -> !qpu.measurement<3> {
  // CHECK: %[[M:.*]] = qillr.measure %[[Q]] {tag = "ordered"} : (!qillr.qreg<3>) -> !qpu.measurement<3>
  %m = qillr.measure %q {tag = "ordered"} : (!qillr.qreg<3>) -> !qpu.measurement<3>
  // CHECK-NEXT: return %[[M]] : !qpu.measurement<3>
  return %m : !qpu.measurement<3>
}

// -----
func.func @extent(%q: !qillr.qreg<1>) {
  // expected-error @+1 {{measurement extent must match input extent}}
  %m = qillr.measure %q : (!qillr.qreg<1>) -> !qpu.measurement<2>
  return
}

// -----
func.func @quantum_extent(%q: !quantum.qubit<1>) {
  // expected-error @+1 {{measurement extent must match input extent}}
  %m, %next = quantum.measure %q : (!quantum.qubit<1>) -> (!qpu.measurement<2>, !quantum.qubit<1>)
  return
}

// -----
func.func @not_a_reference(%m: !qpu.measurement<1>) {
  // expected-error @+1 {{operand #0 must be Fixed-size reference to quantum register storage}}
  %v = "qillr.subview"(%m) <{start = 0 : i64, stop = 0 : i64}> : (!qpu.measurement<1>) -> !qillr.qreg<1>
  return
}

// -----
// expected-error @+1 {{unknown  type `rreg` in dialect `qillr`}}
func.func private @removed_type(!qillr.rreg<1>)

// -----
func.func @removed_allocation() {
  // expected-error @+1 {{unregistered operation 'qillr.ralloc'}}
  %r = "qillr.ralloc"() : () -> !qpu.measurement<1>
  return
}

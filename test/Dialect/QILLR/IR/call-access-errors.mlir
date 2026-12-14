// RUN: quantum-opt %s --split-input-file --verify-diagnostics

qillr.gate @foo(!qillr.qreg<2>)
func.func @extent(%q: !qillr.qreg<5>) {
  %one = qillr.subview %q[1] : !qillr.qreg<5> -> !qillr.qreg<1>
  // expected-error @+1 {{argument 0 type does not match the gate signature}}
  qillr.call @foo(%one) : (!qillr.qreg<1>) -> ()
  return
}

// -----
qillr.gate @foo(!qillr.qreg<1>)
func.func @no_implicit_broadcast(%q: !qillr.qreg<5>) {
  // expected-error @+1 {{argument 0 type does not match the gate signature}}
  qillr.call @foo(%q) : (!qillr.qreg<5>) -> ()
  return
}

// -----
qillr.gate @foo(!qillr.qreg<1>)
func.func @wrong_quantum_type(%angle: f64) {
  // expected-error @+1 {{argument 0 type does not match the gate signature}}
  qillr.call @foo(%angle) : (f64) -> ()
  return
}

// -----
qillr.gate @foo(f64)
func.func @wrong_classical_type(%value: i64) {
  // expected-error @+1 {{argument 0 type does not match the gate signature}}
  qillr.call @foo(%value) : (i64) -> ()
  return
}

// -----
qillr.gate @foo(!qillr.qreg<1>)
func.func @nonvoid(%q: !qillr.qreg<1>) {
  // expected-error @+1 {{requires zero results}}
  qillr.call @foo(%q) : (!qillr.qreg<1>) -> !qillr.qreg<1>
  return
}

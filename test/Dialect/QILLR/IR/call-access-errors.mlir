// RUN: quantum-opt %s --split-input-file --verify-diagnostics

qillr.gate @foo(!qillr.qreg<1>)
func.func @bounds(%q: !qillr.qreg<5>) {
  // expected-error @+1 {{register access is out of bounds}}
  qillr.call @foo(%q[5]) : (!qillr.qreg<5>) -> ()
  return
}

// -----
qillr.gate @foo(!qillr.qreg<2>)
func.func @extent(%q: !qillr.qreg<5>) {
  // expected-error @+1 {{argument 0 selected extent does not match the gate formal extent 2}}
  qillr.call @foo(%q[1]) : (!qillr.qreg<5>) -> ()
  return
}

// -----
qillr.gate @foo(!qillr.qreg<1>)
func.func @no_implicit_broadcast(%q: !qillr.qreg<5>) {
  // expected-error @+1 {{argument 0 selected extent does not match the gate formal extent 1}}
  qillr.call @foo(%q) : (!qillr.qreg<5>) -> ()
  return
}

// -----
qillr.gate @foo(f64)
func.func @classical_selection(%angle: f64) {
  // expected-error @+1 {{only quantum register arguments may have selections}}
  qillr.call @foo(%angle[0]) : (f64) -> ()
  return
}

// -----
qillr.gate @foo(!qillr.qreg<1>)
func.func @wrong_count(%q: !qillr.qreg<5>) {
  // expected-error @+1 {{argumentAccesses must have one entry per operand}}
  "qillr.call"(%q) <{callee = @foo, argumentAccesses = []}> : (!qillr.qreg<5>) -> ()
  return
}

// -----
qillr.gate @foo(!qillr.qreg<1>)
func.func @wrong_index_type(%q: !qillr.qreg<5>) {
  // expected-error @+1 {{scalar accesses must have index type}}
  "qillr.call"(%q) <{callee = @foo, argumentAccesses = [1 : i64]}> : (!qillr.qreg<5>) -> ()
  return
}

// -----
qillr.gate @foo(!qillr.qreg<1>)
func.func @wrong_descriptor(%q: !qillr.qreg<5>) {
  // expected-error @+1 {{access entries must be index integers, ranges, or unit}}
  "qillr.call"(%q) <{callee = @foo, argumentAccesses = ["bad"]}> : (!qillr.qreg<5>) -> ()
  return
}

// -----
qillr.gate @foo(!qillr.qreg<1>)
func.func @conflict(%q: !qillr.qreg<5>) {
  // expected-error @+1 {{argumentAccesses must be written using operand brackets}}
  qillr.call @foo(%q[1]) {argumentAccesses = [1 : index]} : (!qillr.qreg<5>) -> ()
  return
}

// -----
qillr.gate @foo(!qillr.qreg<1>)
func.func @wrong_quantum_type(%angle: f64) {
  // expected-error @+1 {{argument 0 requires a quantum register}}
  qillr.call @foo(%angle) : (f64) -> ()
  return
}

// -----
qillr.gate @foo(f64)
func.func @wrong_classical_type(%value: i64) {
  // expected-error @+1 {{operand types do not match the gate signature}}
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

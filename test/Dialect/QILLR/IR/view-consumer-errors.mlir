// RUN: quantum-opt %s --split-input-file --verify-diagnostics

func.func @alias_roles(%q: !qillr.qreg<4>) {
  %a = qillr.subview %q[0] : !qillr.qreg<4> -> !qillr.qreg<1>
  %b = qillr.subview %q[0] : !qillr.qreg<4> -> !qillr.qreg<1>
  // expected-error @+1 {{gate operands must refer to distinct qubits in each broadcast lane}}
  qillr.CNOT %a, %b : !qillr.qreg<1>, !qillr.qreg<1>
  return
}

// -----
func.func @crossing_lanes(%q: !qillr.qreg<4>) {
  %a = qillr.subview %q[0] [2] : !qillr.qreg<4> -> !qillr.qreg<3>
  %b = qillr.subview %q[2] [0] [-1] : !qillr.qreg<4> -> !qillr.qreg<3>
  // expected-error @+1 {{gate operands must refer to distinct qubits in each broadcast lane}}
  qillr.swap %a, %b : !qillr.qreg<3>, !qillr.qreg<3>
  return
}

// -----
func.func @broadcast_overlap(%q: !qillr.qreg<4>) {
  %one = qillr.subview %q[2] : !qillr.qreg<4> -> !qillr.qreg<1>
  %many = qillr.subview %q[0] [2] : !qillr.qreg<4> -> !qillr.qreg<3>
  // expected-error @+1 {{gate operands must refer to distinct qubits in each broadcast lane}}
  qillr.CNOT %one, %many : !qillr.qreg<1>, !qillr.qreg<3>
  return
}

// -----
qillr.gate @pair(!qillr.qreg<2>, !qillr.qreg<1>)
func.func @call_alias(%q: !qillr.qreg<4>) {
  %even = qillr.subview %q[0] [2] [2] : !qillr.qreg<4> -> !qillr.qreg<2>
  %one = qillr.subview %q[2] : !qillr.qreg<4> -> !qillr.qreg<1>
  // expected-error @+1 {{gate arguments must refer to distinct qubits}}
  qillr.call @pair(%even, %one) : (!qillr.qreg<2>, !qillr.qreg<1>) -> ()
  return
}

// -----
func.func @control_alias(%q: !qillr.qreg<3>) {
  %c = qillr.subview %q[2] : !qillr.qreg<3> -> !qillr.qreg<1>
  %t = qillr.subview %q[1] [2] : !qillr.qreg<3> -> !qillr.qreg<2>
  // expected-error @+1 {{controls and targets must refer to distinct qubits}}
  qillr.ctrl (%c) targets(%t) : (!qillr.qreg<1>, !qillr.qreg<2>) -> () {
  ^bb0(%a: !qillr.qreg<2>):
    qillr.yield
  }
  return
}

// -----
func.func @duplicate_controls(%q: !qillr.qreg<2>) {
  %a = qillr.subview %q[0] : !qillr.qreg<2> -> !qillr.qreg<1>
  %b = qillr.subview %q[0] : !qillr.qreg<2> -> !qillr.qreg<1>
  // expected-error @+1 {{controls must refer to distinct qubits}}
  qillr.ctrl (%a, %b) targets() : (!qillr.qreg<1>, !qillr.qreg<1>) -> () {
    qillr.yield
  }
  return
}

// -----
func.func @wrong_snapshot_size(%one: !qpu.measurement<1>) {
  // expected-error @+1 {{destination extent must match measurement source extent}}
  %bits = qpu.to_bits %one : !qpu.measurement<1> to tensor<2xi1>
  return
}

// -----
func.func @empty_barrier() {
  // expected-error @+1 {{requires at least one explicit operand}}
  "qillr.barrier"() : () -> ()
  return
}

// -----
func.func @nonunitary_control(%c: !qillr.qreg<1>, %q: !qillr.qreg<1>) {
  qillr.ctrl (%c) targets(%q) : (!qillr.qreg<1>, !qillr.qreg<1>) -> () {
  ^bb0(%t: !qillr.qreg<1>):
    // expected-error @+1 {{nonunitary operation is not allowed in qillr.ctrl}}
    qillr.reset %t : !qillr.qreg<1>
    qillr.yield
  }
  return
}

// -----
func.func @duplicate_targets(%c: !qillr.qreg<1>, %q: !qillr.qreg<1>) {
  %a = qillr.subview %q[0] : !qillr.qreg<1> -> !qillr.qreg<1>
  // expected-error @+1 {{target arguments must refer to distinct qubits}}
  qillr.ctrl (%c) targets(%q, %a) : (!qillr.qreg<1>, !qillr.qreg<1>, !qillr.qreg<1>) -> () {
  ^bb0(%x: !qillr.qreg<1>, %y: !qillr.qreg<1>):
    qillr.yield
  }
  return
}

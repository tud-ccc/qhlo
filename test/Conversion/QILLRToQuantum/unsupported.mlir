// RUN: quantum-opt %s --convert-qillr-to-quantum --verify-diagnostics --split-input-file

// Legal per-lane QILLR overlap cannot become simultaneous Quantum operands.
func.func @overlapping_lanes() {
  %q = qillr.alloc : !qillr.qreg<3>
  %a = qillr.subview %q[0] [1] : !qillr.qreg<3> -> !qillr.qreg<2>
  %b = qillr.subview %q[1] [2] : !qillr.qreg<3> -> !qillr.qreg<2>
  // expected-error @+1 {{requires disjoint simultaneous state operands}}
  qillr.CNOT %a, %b : !qillr.qreg<2>, !qillr.qreg<2>
  qillr.dealloc %q : !qillr.qreg<3>
  return
}

// -----

func.func @implicit_broadcast() {
  %q = qillr.alloc : !qillr.qreg<3>
  %a = qillr.subview %q[0] : !qillr.qreg<3> -> !qillr.qreg<1>
  %b = qillr.subview %q[1] [2] : !qillr.qreg<3> -> !qillr.qreg<2>
  // expected-error @+1 {{requires matching primitive operand extents; broadcasting is unsupported}}
  qillr.CNOT %a, %b : !qillr.qreg<1>, !qillr.qreg<2>
  qillr.dealloc %q : !qillr.qreg<3>
  return
}

// -----

// Step 3 support diagnostics. Source verification must succeed.

// Public visibility permits unknown callers: distinct SSA formals alone cannot
// establish the disjointness needed by simultaneous Quantum state operands.
// expected-error @+1 {{requires proven-disjoint quantum formals}}
qillr.gate @unproven_formals(%a: !qillr.qreg<1>, %b: !qillr.qreg<1>) {
  qillr.CNOT %a, %b : !qillr.qreg<1>, !qillr.qreg<1>
  qillr.return
}

// -----

// A borrowed formal is state to return, never an owned allocation to release.
qillr.gate private @release_borrowed(%q: !qillr.qreg<1>) {
  // expected-error @+1 {{cannot deallocate borrowed state}}
  qillr.dealloc %q : !qillr.qreg<1>
  qillr.return
}

// -----

// A source-controlled call cannot hide a nonunitary callee effect.
qillr.gate private @reset_leaf(%q: !qillr.qreg<1>) {
  qillr.reset %q : !qillr.qreg<1>
  qillr.return
}
qillr.gate private @reset_wrapper(%q: !qillr.qreg<1>) {
  qillr.call @reset_leaf(%q) : (!qillr.qreg<1>) -> ()
  qillr.return
}
func.func @nonunitary_call() {
  %q = qillr.alloc : !qillr.qreg<2>
  %c = qillr.subview %q[0] : !qillr.qreg<2> -> !qillr.qreg<1>
  %t = qillr.subview %q[1] : !qillr.qreg<2> -> !qillr.qreg<1>
  qillr.ctrl (%c) targets(%t) : (!qillr.qreg<1>, !qillr.qreg<1>) -> () {
  ^bb0(%arg: !qillr.qreg<1>):
    // expected-error @+1 {{requires a proven-unitary callee in a controlled region}}
    qillr.call @reset_wrapper(%arg) : (!qillr.qreg<1>) -> ()
  }
  qillr.dealloc %q : !qillr.qreg<2>
  return
}

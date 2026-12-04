// RUN: quantum-opt %s --verify-diagnostics --split-input-file

func.func @missing_control(%q: !qillr.qreg<1>) {
  // expected-error @+1 {{requires at least one control}}
  qillr.ctrl () targets(%q) {targetSegments = array<i32: 1>} : (!qillr.qreg<1>) -> () {
  ^bb0(%t: !qillr.qreg<1>):
    qillr.yield
  }
  return
}

// -----

func.func @register_control(%c: !qillr.qreg<2>) {
  // expected-error @+1 {{each control must select one qubit}}
  qillr.ctrl (%c) targets() {targetSegments = array<i32>} : (!qillr.qreg<2>) -> () {
    qillr.yield
  }
  return
}

// -----

func.func @missing_partition(%c: !qillr.qreg<1>, %q: !qillr.qreg<2>) {
  // expected-error @+1 {{targetSegments must have one entry per body argument}}
  qillr.ctrl (%c) targets(%q) {targetSegments = array<i32>} : (!qillr.qreg<1>, !qillr.qreg<2>) -> () {
  ^bb0(%t: !qillr.qreg<2>):
    qillr.yield
  }
  return
}

// -----

func.func @bad_partition(%c: !qillr.qreg<1>, %q: !qillr.qreg<2>) {
  // expected-error @+1 {{targetSegments must partition the target operands}}
  qillr.ctrl (%c) targets(%q) {targetSegments = array<i32: 2>} : (!qillr.qreg<1>, !qillr.qreg<2>) -> () {
  ^bb0(%t: !qillr.qreg<2>):
    qillr.yield
  }
  return
}

// -----

func.func @wrong_extent(%c: !qillr.qreg<1>, %q: !qillr.qreg<2>) {
  // expected-error @+1 {{target selection extent must match its body argument}}
  qillr.ctrl (%c) targets(%q) {targetSegments = array<i32: 1>} : (!qillr.qreg<1>, !qillr.qreg<2>) -> () {
  ^bb0(%t: !qillr.qreg<1>):
    qillr.yield
  }
  return
}

// -----

func.func @captured_qubit(%c: !qillr.qreg<1>, %q: !qillr.qreg<1>) {
  qillr.ctrl (%c) targets(%q) {targetSegments = array<i32: 1>} : (!qillr.qreg<1>, !qillr.qreg<1>) -> () {
  ^bb0(%t: !qillr.qreg<1>):
    // expected-error @+1 {{qubits must be passed through qillr.ctrl body arguments}}
    qillr.X %q : !qillr.qreg<1>
    qillr.yield
  }
  return
}

// -----

func.func @wrong_terminator(%c: !qillr.qreg<1>) {
  // expected-error @+1 {{body must terminate with qillr.yield}}
  qillr.ctrl (%c) targets() {targetSegments = array<i32>} : (!qillr.qreg<1>) -> () {
    llvm.unreachable
  }
  return
}

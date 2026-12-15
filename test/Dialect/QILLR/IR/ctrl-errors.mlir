// RUN: quantum-opt %s --verify-diagnostics --split-input-file

func.func @missing_control(%q: !qillr.qreg<1>) {
  // expected-error @+1 {{requires at least one control}}
  qillr.ctrl () targets(%q) : (!qillr.qreg<1>) -> () {
  ^bb0(%t: !qillr.qreg<1>):
    qillr.yield
  }
  return
}

// -----

func.func @register_control(%c: !qillr.qreg<2>) {
  // expected-error @+1 {{each control must select one qubit}}
  qillr.ctrl (%c) targets() : (!qillr.qreg<2>) -> () {
    qillr.yield
  }
  return
}

// -----

func.func @missing_target(%c: !qillr.qreg<1>) {
  // expected-error @+1 {{requires one target per body argument}}
  qillr.ctrl (%c) targets() : (!qillr.qreg<1>) -> () {
  ^bb0(%t: !qillr.qreg<2>):
    qillr.yield
  }
  return
}

// -----

func.func @wrong_extent(%c: !qillr.qreg<1>, %q: !qillr.qreg<2>) {
  // expected-error @+1 {{target types must match their body arguments}}
  qillr.ctrl (%c) targets(%q) : (!qillr.qreg<1>, !qillr.qreg<2>) -> () {
  ^bb0(%t: !qillr.qreg<1>):
    qillr.yield
  }
  return
}

// -----

func.func @captured_qubit(%c: !qillr.qreg<1>, %q: !qillr.qreg<1>) {
  qillr.ctrl (%c) targets(%q) : (!qillr.qreg<1>, !qillr.qreg<1>) -> () {
  ^bb0(%t: !qillr.qreg<1>):
    // expected-error @+1 {{qubits must be passed through qillr.ctrl body arguments}}
    qillr.X %q : !qillr.qreg<1>
    qillr.yield
  }
  return
}

// -----

func.func @wrong_terminator(%c: !qillr.qreg<1>) {
  // expected-error @+2 {{expects regions to end with 'qillr.yield'}}
  // expected-note @+1 {{in custom textual format, the absence of terminator implies 'qillr.yield'}}
  qillr.ctrl (%c) targets() : (!qillr.qreg<1>) -> () {
    llvm.unreachable
  }
  return
}

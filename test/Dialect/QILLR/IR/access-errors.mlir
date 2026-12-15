// RUN: quantum-opt %s --split-input-file --verify-diagnostics

func.func @mismatched(%a: !qillr.qreg<2>, %b: !qillr.qreg<4>) {
  // expected-error @+1 {{register selections must have equal lengths}}
  qillr.CNOT %a, %b : !qillr.qreg<2>, !qillr.qreg<4>
  return
}

// -----
func.func @measurement_lengths(%q: !qillr.qreg<1>) {
  // Measurement does not broadcast even an extent-one reference.
  // expected-error @+1 {{measurement extent must match input extent}}
  %m = qillr.measure %q : (!qillr.qreg<1>) -> !qpu.measurement<2>
  return
}

// -----
func.func @no_registers() {
  // expected-error @+1 {{requires a single operand}}
  "qillr.H"() : () -> ()
  return
}

// -----
func.func @physical_groups(%q: !qillr.qreg<1>) {
  // expected-error @+1 {{requires a single operand}}
  "qillr.H"(%q, %q) : (!qillr.qreg<1>, !qillr.qreg<1>) -> ()
  return
}

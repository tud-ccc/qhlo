// RUN: quantum-opt %s --split-input-file --verify-diagnostics

func.func @invalid(%q: !qillr.qreg<6>) {
  // expected-error @+1 {{selection is out of bounds}}
  %v = qillr.subview %q[0] [-1] : !qillr.qreg<6> -> !qillr.qreg<1>
  return
}

// -----
func.func @invalid(%q: !qillr.qreg<6>) {
  // expected-error @+1 {{stride must be nonzero}}
  %v = qillr.subview %q[0] [0] [0] : !qillr.qreg<6> -> !qillr.qreg<2>
  return
}

// -----
func.func @invalid(%q: !qillr.qreg<6>) {
  // expected-error @+1 {{selection is out of bounds}}
  %v = qillr.subview %q[0] [-1] [-1] : !qillr.qreg<6> -> !qillr.qreg<2>
  return
}

// -----
func.func @invalid(%q: !qillr.qreg<6>) {
  // expected-error @+1 {{selection is out of bounds}}
  %v = qillr.subview %q[1] [7] [3] : !qillr.qreg<6> -> !qillr.qreg<3>
  return
}

// -----
func.func @invalid(%q: !qillr.qreg<6>) {
  // expected-error @+1 {{result extent must match range size}}
  %v = qillr.subview %q[0] [1] : !qillr.qreg<6> -> !qillr.qreg<1>
  return
}

// -----
func.func @invalid(%q: !qillr.qreg<6>) {
  // expected-error @+1 {{concatenation contains duplicate storage locations}}
  %v = qillr.concat %q, %q : (!qillr.qreg<6>, !qillr.qreg<6>) -> !qillr.qreg<12>
  return
}

// -----
func.func @invalid(%q: !qillr.qreg<6>) {
  // expected-error @+1 {{result extent must equal the sum of input extents}}
  %v = qillr.concat %q : (!qillr.qreg<6>) -> !qillr.qreg<5>
  return
}

// -----
func.func @invalid(%q: !qillr.qreg<6>) {
  // expected-error @+1 {{requires at least one input}}
  %v = "qillr.concat"() : () -> !qillr.qreg<1>
  return
}

// -----
func.func @invalid(%q: !qillr.qreg<6>) {
  // expected-error @+1 {{selection is out of bounds}}
  %v = qillr.subview %q[0] [-9223372036854775808] [-9223372036854775808] : !qillr.qreg<6> -> !qillr.qreg<2>
  return
}


// -----
func.func @nested_overlap(%q: !qillr.qreg<8>) {
  %a = qillr.subview %q[0] [6] [2] : !qillr.qreg<8> -> !qillr.qreg<4>
  %b = qillr.subview %q[7] [1] [-2] : !qillr.qreg<8> -> !qillr.qreg<4>
  %c = qillr.concat %a, %b : (!qillr.qreg<4>, !qillr.qreg<4>) -> !qillr.qreg<8>
  %d = qillr.subview %c[6] [2] [-2] : !qillr.qreg<8> -> !qillr.qreg<3>
  %e = qillr.subview %q[3] : !qillr.qreg<8> -> !qillr.qreg<1>
  // expected-error @+1 {{concatenation contains duplicate storage locations}}
  %v = qillr.concat %d, %e : (!qillr.qreg<3>, !qillr.qreg<1>) -> !qillr.qreg<4>
  return
}


// -----
func.func @overflow(%a: !qillr.qreg<9223372036854775807>, %b: !qillr.qreg<1>) {
  // expected-error @+1 {{concatenated extent overflows int64}}
  %v = qillr.concat %a, %b : (!qillr.qreg<9223372036854775807>, !qillr.qreg<1>) -> !qillr.qreg<1>
  return
}


// -----
func.func @wrong_direction(%q: !qillr.qreg<6>) {
  // expected-error @+1 {{range must be nonempty and fit int64}}
  %v = qillr.subview %q[4] [1] : !qillr.qreg<6> -> !qillr.qreg<1>
  return
}

// -----
func.func @stop_out_of_bounds(%q: !qillr.qreg<6>) {
  // expected-error @+1 {{selection is out of bounds}}
  %v = qillr.subview %q[0] [6] [4] : !qillr.qreg<6> -> !qillr.qreg<2>
  return
}

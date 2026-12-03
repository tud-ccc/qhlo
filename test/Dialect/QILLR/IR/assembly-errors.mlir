// RUN: quantum-opt %s --split-input-file --verify-diagnostics

func.func @zero_stride(%q: !qillr.qreg<4>) {
  // expected-error @+1 {{range stride must be nonzero}}
  qillr.H %q[0:0:3] : !qillr.qreg<4>
  return
}

// -----
func.func @missing_type(%q: !qillr.qreg<4>) {
  // expected-error @+1 {{number of operands and types do not match: got 2 operands and 1 types}}
  qillr.H (%q[0], %q[1]) : !qillr.qreg<4>
  return
}

// -----
func.func @empty_group(%q: !qillr.qreg<4>) {
  // expected-error @+1 {{expected SSA operand}}
  qillr.H () : !qillr.qreg<4>
  return
}

// -----
func.func @conflict(%q: !qillr.qreg<4>) {
  // expected-error @+1 {{access properties must be written using operand brackets}}
  qillr.H %q[0] {inputAccesses = [1 : index]} : !qillr.qreg<4>
  return
}

// -----
func.func @release_range(%q: !qillr.qreg<4>) {
  // expected-error @+1 {{register access is out of bounds}}
  qillr.deallocate %q[0:1:4] : !qillr.qreg<4>
  return
}

// -----
func.func @explicit_segments(%a: !qillr.qreg<4>, %b: !qillr.qreg<4>) {
  // expected-error @+1 {{operandSegmentSizes is inferred from register groups}}
  qillr.CNOT %a, %b {operand_segment_sizes = array<i32: 1, 1>} : !qillr.qreg<4>, !qillr.qreg<4>
  return
}

// -----
func.func @missing_group_type(%a: !qillr.qreg<4>, %b: !qillr.qreg<4>) {
  // expected-error @+1 {{expected one type per backing register operand}}
  qillr.CNOT (%a[0], %a[1]), %b[0:1] : !qillr.qreg<4>, !qillr.qreg<4>
  return
}

// RUN: quantum-opt %s --split-input-file --verify-diagnostics

// expected-error @+1 {{range stride must be nonzero}}
#invalid = #qillr.range<start = 0, stop = 3, stride = 0>

// -----
// expected-error @+1 {{range must select at least one element}}
#invalid = #qillr.range<start = 3, stop = 0, stride = 1>

// -----
// expected-error @+1 {{range bounds must be nonnegative}}
#invalid = #qillr.range<start = -1, stop = 3, stride = 1>

// -----
func.func @out_of_bounds(%q: !qillr.qreg<4>) {
  // expected-error @+1 {{register access is out of bounds}}
  "qillr.H"(%q) <{inputAccesses = [#qillr.range<start = 0, stop = 4, stride = 2>]}>
    : (!qillr.qreg<4>) -> ()
  return
}

// -----
func.func @wrong_count(%q: !qillr.qreg<4>) {
  // expected-error @+1 {{must have one entry per register operand}}
  "qillr.H"(%q) <{inputAccesses = []}> : (!qillr.qreg<4>) -> ()
  return
}

// -----
func.func @conflict(%q: !qillr.qreg<4>) {
  // expected-error @+1 {{cannot combine inputAccesses and index}}
  "qillr.H"(%q) <{index = [0], inputAccesses = [1 : index]}> : (!qillr.qreg<4>) -> ()
  return
}

// -----
func.func @mismatched(%a: !qillr.qreg<4>, %b: !qillr.qreg<4>) {
  // A range of length one is not a scalar broadcast operand.
  // expected-error @+1 {{register selections must have equal lengths}}
  "qillr.CNOT"(%a, %b) <{operandSegmentSizes = array<i32: 1, 1>, controlAccesses = [#qillr.range<start = 0, stop = 0, stride = 1>]}>
    : (!qillr.qreg<4>, !qillr.qreg<4>) -> ()
  return
}

// -----
func.func @scalar_type(%q: !qillr.qreg<4>) {
  // expected-error @+1 {{scalar accesses must have index type}}
  "qillr.H"(%q) <{inputAccesses = [1 : i64]}> : (!qillr.qreg<4>) -> ()
  return
}

// -----
func.func @no_registers() {
  // expected-error @+1 {{register operand groups must not be empty}}
  "qillr.H"() : () -> ()
  return
}

// -----
func.func @measurement_lengths(%q: !qillr.qreg<4>, %r: !qillr.rreg<2>) {
  // expected-error @+1 {{register selections must have equal lengths}}
  "qillr.measure"(%q, %r) <{operandSegmentSizes = array<i32: 1, 1>}>
    : (!qillr.qreg<4>, !qillr.rreg<2>) -> ()
  return
}

// -----
func.func @duplicate_locations(%q: !qillr.qreg<8>) {
  // expected-error @+1 {{must not contain duplicate storage locations}}
  "qillr.H"(%q, %q) <{inputAccesses = [
    #qillr.range<start = 0, stop = 6, stride = 2>,
    #qillr.range<start = 6, stop = 0, stride = -3>
  ]}> : (!qillr.qreg<8>, !qillr.qreg<8>) -> ()
  return
}

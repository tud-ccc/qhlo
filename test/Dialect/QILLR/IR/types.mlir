// RUN: quantum-opt %s --split-input-file --verify-diagnostics | FileCheck %s

// Extents survive function boundaries, and allocations derive their size from
// their result types without a separate size property.
// CHECK-LABEL: func.func @registers(
// CHECK-SAME: !qillr.qreg<4>
// CHECK-SAME: !qillr.rreg<2>
func.func @registers(%q: !qillr.qreg<4>, %r: !qillr.rreg<2>) {
  // CHECK: "qillr.alloc"() : () -> !qillr.qreg<8>
  %storage = "qillr.alloc"() : () -> !qillr.qreg<8>
  // CHECK: "qillr.ralloc"() : () -> !qillr.rreg<3>
  %results = "qillr.ralloc"() : () -> !qillr.rreg<3>
  "qillr.X"(%q) <{index = [3]}> : (!qillr.qreg<4>) -> ()
  "qillr.measure"(%q, %r) <{inputIndex = [3], operandSegmentSizes = array<i32: 1, 1>, resultIndex = [1]}> : (!qillr.qreg<4>, !qillr.rreg<2>) -> ()
  return
}

// -----

// expected-error @+1 {{expected a positive register extent}}
func.func @zero_quantum_extent(%q: !qillr.qreg<0>)

// -----

// expected-error @+1 {{expected a positive register extent}}
func.func @negative_quantum_extent(%q: !qillr.qreg<-1>)

// -----

// expected-error @+1 {{expected a positive register extent}}
func.func @zero_result_extent(%r: !qillr.rreg<0>)

// -----

// expected-error @+1 {{expected a positive register extent}}
func.func @negative_result_extent(%r: !qillr.rreg<-2>)

// -----

func.func private @takes_four(!qillr.qreg<4>)
func.func @mismatched_extent(%q: !qillr.qreg<2>) {
  // expected-error @+1 {{operand type mismatch}}
  func.call @takes_four(%q) : (!qillr.qreg<2>) -> ()
  return
}

// RUN: quantum-opt %s --split-input-file --verify-diagnostics | FileCheck %s

// Extents survive function boundaries, and allocations derive their size from
// their result types without a separate size property.
// CHECK-LABEL: func.func @registers(
// CHECK-SAME: !qillr.qreg<4>
func.func @registers(%q: !qillr.qreg<4>) {
  // CHECK: qillr.alloc : !qillr.qreg<8>
  %storage = "qillr.alloc"() : () -> !qillr.qreg<8>
  "qillr.X"(%q) : (!qillr.qreg<4>) -> ()
  %two = qillr.subview %q[0] [1] : !qillr.qreg<4> -> !qillr.qreg<2>
  %m = qillr.measure %two : (!qillr.qreg<2>) -> !qpu.measurement<2>
  return
}


// -----
// expected-error @+1 {{expected a positive register extent}}
func.func @zero_quantum_extent(%q: !qillr.qreg<0>)


// -----
// expected-error @+1 {{expected a positive register extent}}
func.func @negative_quantum_extent(%q: !qillr.qreg<-1>)


// -----
func.func private @takes_four(!qillr.qreg<4>)
func.func @mismatched_extent(%q: !qillr.qreg<2>) {
  // expected-error @+1 {{operand type mismatch}}
  func.call @takes_four(%q) : (!qillr.qreg<2>) -> ()
  return
}

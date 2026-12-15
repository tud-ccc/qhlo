// RUN: quantum-opt %s | FileCheck %s --implicit-check-not=qillr.yield
// RUN: quantum-opt %s --mlir-print-op-generic | FileCheck %s --check-prefix=GENERIC

// Custom syntax supplies no yield; generic IR must still contain one per body.
// CHECK-LABEL: func.func @implicit(
// CHECK: qillr.ctrl
// CHECK: qillr.H
// CHECK: qillr.broadcast
// CHECK: qillr.X
// GENERIC: "qillr.ctrl"
// GENERIC: "qillr.H"
// GENERIC-NEXT: "qillr.yield"() : () -> ()
// GENERIC: "qillr.broadcast"
// GENERIC: "qillr.X"
// GENERIC-NEXT: "qillr.yield"() : () -> ()
func.func @implicit(%c: !qillr.qreg<1>, %q: !qillr.qreg<3>) {
  qillr.ctrl (%c) targets(%q) : (!qillr.qreg<1>, !qillr.qreg<3>) -> () {
  ^bb0(%t: !qillr.qreg<3>):
    qillr.H %t : !qillr.qreg<3>
  }
  qillr.broadcast (%q) map affine_map<(i) -> (i)> : (!qillr.qreg<3>) {
  ^bb0(%t: !qillr.qreg<1>):
    qillr.X %t : !qillr.qreg<1>
  }
  return
}

// Explicit spelling remains accepted, including an otherwise empty body.
// CHECK-LABEL: func.func @empty(
// CHECK: qillr.ctrl
// CHECK: qillr.broadcast
// GENERIC-LABEL: sym_name = "empty"
func.func @empty(%c: !qillr.qreg<1>, %q: !qillr.qreg<1>) {
  qillr.ctrl (%c) targets() : (!qillr.qreg<1>) -> () {
    qillr.yield
  }
  qillr.broadcast (%q) map affine_map<(i) -> (i)> : (!qillr.qreg<1>) {
  ^bb0(%t: !qillr.qreg<1>):
  }
  return
}

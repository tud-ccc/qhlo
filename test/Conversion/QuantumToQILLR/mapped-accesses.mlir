// RUN: quantum-opt %s --convert-quantum-to-qillr | FileCheck %s
// RUN: quantum-opt %s --convert-quantum-to-qillr --qillr-expand-accesses | FileCheck %s --check-prefix=EXPAND

// CHECK-LABEL: func.func @strided_gates(
// CHECK: %[[A:.*]] = qillr.alloc : !qillr.qreg<8>
// CHECK: %[[B:.*]] = qillr.alloc : !qillr.qreg<3>
// CHECK: qillr.CNOT %[[A]][1:2:5], %[[B]] : !qillr.qreg<8>, !qillr.qreg<3>
// CHECK: qillr.U1({{.*}}) %[[A]][1:2:5]
// CHECK: qillr.U2({{.*}}) %[[A]][1:2:5]
// CHECK: qillr.U3({{.*}}) %[[A]][1:2:5]
// CHECK: qillr.reset %[[A]][1:2:5]
// CHECK: qillr.barrier (%[[A]][1:2:5], %[[B]])
// CHECK: %[[R:.*]] = qillr.ralloc : !qillr.rreg<3>
// CHECK: qillr.measure %[[A]][1:2:5], %[[R]] : !qillr.qreg<8>, !qillr.rreg<3>
// CHECK: qillr.deallocate %[[A]][1:2:5]
// CHECK: qillr.deallocate %[[B]] : !qillr.qreg<3>
// EXPAND-LABEL: func.func @strided_gates(
// EXPAND: %[[A:.*]] = qillr.alloc : !qillr.qreg<8>
// EXPAND: %[[B:.*]] = qillr.alloc : !qillr.qreg<3>
// EXPAND: qillr.CNOT %[[A]][1], %[[B]][0]
// EXPAND-NEXT: qillr.CNOT %[[A]][3], %[[B]][1]
// EXPAND-NEXT: qillr.CNOT %[[A]][5], %[[B]][2]
// EXPAND: qillr.deallocate %[[A]][1]
// EXPAND-NEXT: qillr.deallocate %[[A]][3]
// EXPAND-NEXT: qillr.deallocate %[[A]][5]
// EXPAND-NEXT: qillr.deallocate %[[B]][0]
// EXPAND-NEXT: qillr.deallocate %[[B]][1]
// EXPAND-NEXT: qillr.deallocate %[[B]][2]
func.func @strided_gates(%angle: f64) -> tensor<3xi1> {
  %a = "quantum.alloc"() : () -> !quantum.qubit<8>
  %b = "quantum.alloc"() : () -> !quantum.qubit<3>
  %a0, %a1, %a2, %a3, %a4, %a5, %a6, %a7 = "quantum.split"(%a) : (!quantum.qubit<8>) -> (!quantum.qubit<1>, !quantum.qubit<1>, !quantum.qubit<1>, !quantum.qubit<1>, !quantum.qubit<1>, !quantum.qubit<1>, !quantum.qubit<1>, !quantum.qubit<1>)
  %odd = "quantum.merge"(%a1, %a3, %a5) : (!quantum.qubit<1>, !quantum.qubit<1>, !quantum.qubit<1>) -> !quantum.qubit<3>
  %control, %target = "quantum.CNOT"(%odd, %b) : (!quantum.qubit<3>, !quantum.qubit<3>) -> (!quantum.qubit<3>, !quantum.qubit<3>)
  %u1 = "quantum.U1"(%control, %angle) : (!quantum.qubit<3>, f64) -> !quantum.qubit<3>
  %u2 = "quantum.U2"(%u1, %angle, %angle) : (!quantum.qubit<3>, f64, f64) -> !quantum.qubit<3>
  %u3 = "quantum.U3"(%u2, %angle, %angle, %angle) : (!quantum.qubit<3>, f64, f64, f64) -> !quantum.qubit<3>
  %reset = "quantum.reset"(%u3) : (!quantum.qubit<3>) -> !quantum.qubit<3>
  %x, %y = "quantum.barrier"(%reset, %target) : (!quantum.qubit<3>, !quantum.qubit<3>) -> (!quantum.qubit<3>, !quantum.qubit<3>)
  %bits, %q = "quantum.measure"(%x) : (!quantum.qubit<3>) -> (!quantum.measurement<3>, !quantum.qubit<3>)
  %tensor = "qpu.to_bits"(%bits) : (!quantum.measurement<3>) -> tensor<3xi1>
  "quantum.deallocate"(%q) : (!quantum.qubit<3>) -> ()
  "quantum.deallocate"(%y) : (!quantum.qubit<3>) -> ()
  return %tensor : tensor<3xi1>
}

// CHECK-LABEL: func.func @mixed_split(
// CHECK: %[[A:.*]] = qillr.alloc : !qillr.qreg<4>
// CHECK: %[[B:.*]] = qillr.alloc : !qillr.qreg<2>
// CHECK: qillr.H (%[[A]][2:1:3], %[[B]], %[[A]][0:1:1])
// CHECK: qillr.swap (%[[A]][2:1:3], %[[B]][0]), (%[[B]][1], %[[A]][0:1:1])
// CHECK: qillr.deallocate (%[[A]][2:1:3], %[[B]][0])
// CHECK: qillr.deallocate (%[[B]][1], %[[A]][0:1:1])
// EXPAND-LABEL: func.func @mixed_split(
// EXPAND: %[[A:.*]] = qillr.alloc : !qillr.qreg<4>
// EXPAND: %[[B:.*]] = qillr.alloc : !qillr.qreg<2>
// EXPAND: qillr.swap %[[A]][2], %[[B]][1]
// EXPAND-NEXT: qillr.swap %[[A]][3], %[[A]][0]
// EXPAND-NEXT: qillr.swap %[[B]][0], %[[A]][1]
func.func @mixed_split() {
  %a = "quantum.alloc"() : () -> !quantum.qubit<4>
  %b = "quantum.alloc"() : () -> !quantum.qubit<2>
  %a01, %a23 = "quantum.split"(%a) : (!quantum.qubit<4>) -> (!quantum.qubit<2>, !quantum.qubit<2>)
  %m = "quantum.merge"(%a23, %b, %a01) : (!quantum.qubit<2>, !quantum.qubit<2>, !quantum.qubit<2>) -> !quantum.qubit<6>
  %h = "quantum.H"(%m) : (!quantum.qubit<6>) -> !quantum.qubit<6>
  %x, %y = "quantum.split"(%h) : (!quantum.qubit<6>) -> (!quantum.qubit<3>, !quantum.qubit<3>)
  %s0, %s1 = "quantum.SWAP"(%x, %y) : (!quantum.qubit<3>, !quantum.qubit<3>) -> (!quantum.qubit<3>, !quantum.qubit<3>)
  "quantum.deallocate"(%s0) : (!quantum.qubit<3>) -> ()
  "quantum.deallocate"(%s1) : (!quantum.qubit<3>) -> ()
  return
}

// CHECK-LABEL: func.func @descending(
// CHECK: %[[A:.*]] = qillr.alloc : !qillr.qreg<4>
// CHECK: qillr.H %[[A]][3:-1:1]
// EXPAND-LABEL: func.func @descending(
// EXPAND: %[[A:.*]] = qillr.alloc : !qillr.qreg<4>
// EXPAND: qillr.H %[[A]][3]
// EXPAND-NEXT: qillr.H %[[A]][2]
// EXPAND-NEXT: qillr.H %[[A]][1]
func.func @descending() {
  %a = "quantum.alloc"() : () -> !quantum.qubit<4>
  %a0, %a1, %a2, %a3 = "quantum.split"(%a) : (!quantum.qubit<4>) -> (!quantum.qubit<1>, !quantum.qubit<1>, !quantum.qubit<1>, !quantum.qubit<1>)
  %r = "quantum.merge"(%a3, %a2, %a1) : (!quantum.qubit<1>, !quantum.qubit<1>, !quantum.qubit<1>) -> !quantum.qubit<3>
  %h = "quantum.H"(%r) : (!quantum.qubit<3>) -> !quantum.qubit<3>
  return
}

// CHECK-LABEL: func.func @three_roles(
// CHECK: %[[A:.*]] = qillr.alloc : !qillr.qreg<3>
// CHECK: qillr.cswap %[[A]][0], %[[A]][1], %[[A]][2]
// CHECK: qillr.CCX %[[A]][0], %[[A]][1], %[[A]][2]
// EXPAND-LABEL: func.func @three_roles(
// EXPAND: qillr.cswap
// EXPAND: qillr.CCX
func.func @three_roles() {
  %a = "quantum.alloc"() : () -> !quantum.qubit<3>
  %a0, %a1, %a2 = "quantum.split"(%a) : (!quantum.qubit<3>) -> (!quantum.qubit<1>, !quantum.qubit<1>, !quantum.qubit<1>)
  %c, %x, %y = "quantum.CSWAP"(%a0, %a1, %a2) : (!quantum.qubit<1>, !quantum.qubit<1>, !quantum.qubit<1>) -> (!quantum.qubit<1>, !quantum.qubit<1>, !quantum.qubit<1>)
  %c1, %c2, %target = "quantum.CCX"(%c, %x, %y) : (!quantum.qubit<1>, !quantum.qubit<1>, !quantum.qubit<1>) -> (!quantum.qubit<1>, !quantum.qubit<1>, !quantum.qubit<1>)
  return
}

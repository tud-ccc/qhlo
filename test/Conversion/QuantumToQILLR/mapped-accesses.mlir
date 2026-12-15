// RUN: quantum-opt %s --convert-quantum-to-qillr | FileCheck %s

// CHECK-LABEL: func.func @strided_gates(
// CHECK: %[[A:.*]] = qillr.alloc : !qillr.qreg<8>
// CHECK: %[[B:.*]] = qillr.alloc : !qillr.qreg<3>
// CHECK: %[[REF1:.*]] = qillr.subview %[[A]][1] [5] [2] : !qillr.qreg<8> -> !qillr.qreg<3>
// CHECK: qillr.CNOT %[[REF1]], %[[B]] : !qillr.qreg<3>, !qillr.qreg<3>
// CHECK: %[[REF2:.*]] = qillr.subview %[[A]][1] [5] [2] : !qillr.qreg<8> -> !qillr.qreg<3>
// CHECK: qillr.U1({{.*}}) %[[REF2]]
// CHECK: %[[REF3:.*]] = qillr.subview %[[A]][1] [5] [2] : !qillr.qreg<8> -> !qillr.qreg<3>
// CHECK: qillr.U2({{.*}}) %[[REF3]]
// CHECK: %[[REF4:.*]] = qillr.subview %[[A]][1] [5] [2] : !qillr.qreg<8> -> !qillr.qreg<3>
// CHECK: qillr.U3({{.*}}) %[[REF4]]
// CHECK: %[[REF5:.*]] = qillr.subview %[[A]][1] [5] [2] : !qillr.qreg<8> -> !qillr.qreg<3>
// CHECK: qillr.reset %[[REF5]]
// CHECK: %[[REF6:.*]] = qillr.subview %[[A]][1] [5] [2] : !qillr.qreg<8> -> !qillr.qreg<3>
// CHECK: qillr.barrier %[[REF6]], %[[B]]
// CHECK: %[[REF7:.*]] = qillr.subview %[[A]][1] [5] [2] : !qillr.qreg<8> -> !qillr.qreg<3>
// CHECK: %[[R:.*]] = qillr.measure %[[REF7]] : (!qillr.qreg<3>) -> !qpu.measurement<3>
// CHECK: qillr.dealloc %[[A]] : !qillr.qreg<8>
// CHECK: qillr.dealloc %[[B]] : !qillr.qreg<3>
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
  %bits, %q = "quantum.measure"(%x) : (!quantum.qubit<3>) -> (!qpu.measurement<3>, !quantum.qubit<3>)
  %tensor = "qpu.to_bits"(%bits) : (!qpu.measurement<3>) -> tensor<3xi1>
  %whole = quantum.merge %q, %a0, %a2, %a4, %a6, %a7 : (!quantum.qubit<3>, !quantum.qubit<1>, !quantum.qubit<1>, !quantum.qubit<1>, !quantum.qubit<1>, !quantum.qubit<1>) -> !quantum.qubit<8>
  quantum.dealloc %whole : !quantum.qubit<8>
  "quantum.dealloc"(%y) : (!quantum.qubit<3>) -> ()
  return %tensor : tensor<3xi1>
}

// CHECK-LABEL: func.func @mixed_split(
// CHECK: %[[A:.*]] = qillr.alloc : !qillr.qreg<4>
// CHECK: %[[B:.*]] = qillr.alloc : !qillr.qreg<2>
// CHECK: %[[REF8:.*]] = qillr.subview %[[A]][2] [3] : !qillr.qreg<4> -> !qillr.qreg<2>
// CHECK: %[[REF9:.*]] = qillr.subview %[[A]][0] [1] : !qillr.qreg<4> -> !qillr.qreg<2>
// CHECK: %[[JOIN10:.*]] = qillr.concat %[[REF8]], %[[B]], %[[REF9]] : (!qillr.qreg<2>, !qillr.qreg<2>, !qillr.qreg<2>) -> !qillr.qreg<6>
// CHECK: qillr.H %[[JOIN10]]
// CHECK: %[[REF11:.*]] = qillr.subview %[[A]][2] [3] : !qillr.qreg<4> -> !qillr.qreg<2>
// CHECK: %[[REF12:.*]] = qillr.subview %[[B]][0] : !qillr.qreg<2> -> !qillr.qreg<1>
// CHECK: %[[JOIN15:.*]] = qillr.concat %[[REF11]], %[[REF12]] : (!qillr.qreg<2>, !qillr.qreg<1>) -> !qillr.qreg<3>
// CHECK: %[[REF13:.*]] = qillr.subview %[[B]][1] : !qillr.qreg<2> -> !qillr.qreg<1>
// CHECK: %[[REF14:.*]] = qillr.subview %[[A]][0] [1] : !qillr.qreg<4> -> !qillr.qreg<2>
// CHECK: %[[JOIN16:.*]] = qillr.concat %[[REF13]], %[[REF14]] : (!qillr.qreg<1>, !qillr.qreg<2>) -> !qillr.qreg<3>
// CHECK: qillr.swap %[[JOIN15]], %[[JOIN16]]
// CHECK: qillr.dealloc %[[A]] : !qillr.qreg<4>
// CHECK: qillr.dealloc %[[B]] : !qillr.qreg<2>
func.func @mixed_split() {
  %a = "quantum.alloc"() : () -> !quantum.qubit<4>
  %b = "quantum.alloc"() : () -> !quantum.qubit<2>
  %a01, %a23 = "quantum.split"(%a) : (!quantum.qubit<4>) -> (!quantum.qubit<2>, !quantum.qubit<2>)
  %m = "quantum.merge"(%a23, %b, %a01) : (!quantum.qubit<2>, !quantum.qubit<2>, !quantum.qubit<2>) -> !quantum.qubit<6>
  %h = "quantum.H"(%m) : (!quantum.qubit<6>) -> !quantum.qubit<6>
  %x, %y = "quantum.split"(%h) : (!quantum.qubit<6>) -> (!quantum.qubit<3>, !quantum.qubit<3>)
  %s0, %s1 = "quantum.SWAP"(%x, %y) : (!quantum.qubit<3>, !quantum.qubit<3>) -> (!quantum.qubit<3>, !quantum.qubit<3>)
  %whole = quantum.merge %s0, %s1 : (!quantum.qubit<3>, !quantum.qubit<3>) -> !quantum.qubit<6>
  quantum.dealloc %whole : !quantum.qubit<6>
  return
}

// CHECK-LABEL: func.func @descending(
// CHECK: %[[A:.*]] = qillr.alloc : !qillr.qreg<4>
// CHECK: %[[REF17:.*]] = qillr.subview %[[A]][3] [1] [-1] : !qillr.qreg<4> -> !qillr.qreg<3>
// CHECK: qillr.H %[[REF17]]
func.func @descending() {
  %a = "quantum.alloc"() : () -> !quantum.qubit<4>
  %a0, %a1, %a2, %a3 = "quantum.split"(%a) : (!quantum.qubit<4>) -> (!quantum.qubit<1>, !quantum.qubit<1>, !quantum.qubit<1>, !quantum.qubit<1>)
  %r = "quantum.merge"(%a3, %a2, %a1) : (!quantum.qubit<1>, !quantum.qubit<1>, !quantum.qubit<1>) -> !quantum.qubit<3>
  %h = "quantum.H"(%r) : (!quantum.qubit<3>) -> !quantum.qubit<3>
  return
}

// CHECK-LABEL: func.func @three_roles(
// CHECK: %[[A:.*]] = qillr.alloc : !qillr.qreg<3>
// CHECK: %[[REF18:.*]] = qillr.subview %[[A]][0] : !qillr.qreg<3> -> !qillr.qreg<1>
// CHECK: %[[REF19:.*]] = qillr.subview %[[A]][1] : !qillr.qreg<3> -> !qillr.qreg<1>
// CHECK: %[[REF20:.*]] = qillr.subview %[[A]][2] : !qillr.qreg<3> -> !qillr.qreg<1>
// CHECK: qillr.cswap %[[REF18]], %[[REF19]], %[[REF20]]
// CHECK: %[[REF21:.*]] = qillr.subview %[[A]][0] : !qillr.qreg<3> -> !qillr.qreg<1>
// CHECK: %[[REF22:.*]] = qillr.subview %[[A]][1] : !qillr.qreg<3> -> !qillr.qreg<1>
// CHECK: %[[REF23:.*]] = qillr.subview %[[A]][2] : !qillr.qreg<3> -> !qillr.qreg<1>
// CHECK: qillr.CCX %[[REF21]], %[[REF22]], %[[REF23]]
func.func @three_roles() {
  %a = "quantum.alloc"() : () -> !quantum.qubit<3>
  %a0, %a1, %a2 = "quantum.split"(%a) : (!quantum.qubit<3>) -> (!quantum.qubit<1>, !quantum.qubit<1>, !quantum.qubit<1>)
  %c, %x, %y = "quantum.CSWAP"(%a0, %a1, %a2) : (!quantum.qubit<1>, !quantum.qubit<1>, !quantum.qubit<1>) -> (!quantum.qubit<1>, !quantum.qubit<1>, !quantum.qubit<1>)
  %c1, %c2, %target = "quantum.CCX"(%c, %x, %y) : (!quantum.qubit<1>, !quantum.qubit<1>, !quantum.qubit<1>) -> (!quantum.qubit<1>, !quantum.qubit<1>, !quantum.qubit<1>)
  return
}

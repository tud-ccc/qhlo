// RUN: quantum-opt %s | FileCheck %s
// RUN: quantum-opt %s | quantum-opt | FileCheck %s
// RUN: quantum-opt %s --canonicalize --cse | FileCheck %s --check-prefix=STRUCTURE

// A singleton control is reused in ascending lane order. Its parameter is a
// classical capture, while all quantum references enter through block arguments.
// CHECK-DAG: #[[MAP:.*]] = affine_map<(d0) -> (0, d0)>
// CHECK-DAG: #[[FOUR:.*]] = affine_map<(d0) -> (0, d0, 0, d0)>
// CHECK-LABEL: func.func @primitive(
// CHECK-SAME: %[[ANGLE:[^:]+]]: f64)
// CHECK: %[[CONTROL:.*]] = qillr.alloc : !qillr.qreg<1>
// CHECK: %[[TARGETS:.*]] = qillr.alloc : !qillr.qreg<4>
// CHECK: qillr.broadcast (%[[CONTROL]], %[[TARGETS]]) map #[[MAP]] : (!qillr.qreg<1>, !qillr.qreg<4>) {
// CHECK-NEXT: ^bb0(%[[C:[^:]+]]: !qillr.qreg<1>, %[[T:[^:]+]]: !qillr.qreg<1>):
// CHECK-NEXT: qillr.CRz(%[[ANGLE]]) %[[C]], %[[T]] : !qillr.qreg<1>, !qillr.qreg<1>
// CHECK-NEXT: }
// STRUCTURE-LABEL: func.func @primitive(
// STRUCTURE: qillr.broadcast
// STRUCTURE: qillr.CRz
// STRUCTURE: }
func.func @primitive(%angle: f64) {
  %c = qillr.alloc : !qillr.qreg<1>
  %t = qillr.alloc : !qillr.qreg<4>
  qillr.broadcast (%c, %t) map affine_map<(i) -> (0, i)> : (!qillr.qreg<1>, !qillr.qreg<4>) {
  ^bb0(%control: !qillr.qreg<1>, %target: !qillr.qreg<1>):
    qillr.CRz(%angle) %control, %target : !qillr.qreg<1>, !qillr.qreg<1>
  }
  qillr.dealloc %c : !qillr.qreg<1>
  qillr.dealloc %t : !qillr.qreg<4>
  return
}

qillr.gate @local(%a: !qillr.qreg<1>, %b: !qillr.qreg<1>) {
  qillr.CNOT %a, %b : !qillr.qreg<1>, !qillr.qreg<1>
  qillr.return
}

// View layout and broadcast selection are separate. A reversed, strided view
// and a concatenation still bind singleton references to an exactly typed call.
// CHECK-LABEL: func.func @call_over_views()
// CHECK: %[[Q:.*]] = qillr.alloc : !qillr.qreg<8>
// CHECK: %[[R:.*]] = qillr.alloc : !qillr.qreg<4>
// CHECK: %[[REVERSE:.*]] = qillr.subview %[[Q]][7] [1] [-2] : !qillr.qreg<8> -> !qillr.qreg<4>
// CHECK: %[[LO:.*]] = qillr.subview %[[R]][0] [1] : !qillr.qreg<4> -> !qillr.qreg<2>
// CHECK: %[[HI:.*]] = qillr.subview %[[R]][2] [3] : !qillr.qreg<4> -> !qillr.qreg<2>
// CHECK: %[[BOTH:.*]] = qillr.concat %[[HI]], %[[LO]] : (!qillr.qreg<2>, !qillr.qreg<2>) -> !qillr.qreg<4>
// CHECK: qillr.broadcast (%[[REVERSE]], %[[BOTH]]) map {{.*}} : (!qillr.qreg<4>, !qillr.qreg<4>) {
// CHECK-NEXT: ^bb0(%[[A:[^:]+]]: !qillr.qreg<1>, %[[B:[^:]+]]: !qillr.qreg<1>):
// CHECK-NEXT: qillr.call @local(%[[A]], %[[B]]) : (!qillr.qreg<1>, !qillr.qreg<1>) -> ()
// CHECK-NEXT: }
func.func @call_over_views() {
  %q = qillr.alloc : !qillr.qreg<8>
  %r = qillr.alloc : !qillr.qreg<4>
  %reverse = qillr.subview %q[7] [1] [-2] : !qillr.qreg<8> -> !qillr.qreg<4>
  %lo = qillr.subview %r[0] [1] : !qillr.qreg<4> -> !qillr.qreg<2>
  %hi = qillr.subview %r[2] [3] : !qillr.qreg<4> -> !qillr.qreg<2>
  %both = qillr.concat %hi, %lo : (!qillr.qreg<2>, !qillr.qreg<2>) -> !qillr.qreg<4>
  qillr.broadcast (%reverse, %both) map affine_map<(i) -> (i, i)> : (!qillr.qreg<4>, !qillr.qreg<4>) {
  ^bb0(%a: !qillr.qreg<1>, %b: !qillr.qreg<1>):
    qillr.call @local(%a, %b) : (!qillr.qreg<1>, !qillr.qreg<1>) -> ()
  }
  return
}

// A fixed nonzero element can also be reused. Nested broadcasts have their own
// lexical lane bindings and may contain controlled regions.
// CHECK-LABEL: func.func @nested()
// CHECK: qillr.broadcast {{.*}} map {{.*}} : (!qillr.qreg<2>, !qillr.qreg<4>) {
// CHECK-NEXT: ^bb0(%[[FIXED:[^:]+]]: !qillr.qreg<1>, %[[LANE:[^:]+]]: !qillr.qreg<1>):
// CHECK-NEXT: qillr.broadcast (%[[FIXED]], %[[LANE]]) map {{.*}} : (!qillr.qreg<1>, !qillr.qreg<1>) {
// CHECK-NEXT: ^bb0(%[[C:[^:]+]]: !qillr.qreg<1>, %[[T:[^:]+]]: !qillr.qreg<1>):
// CHECK-NEXT: qillr.ctrl (%[[C]]) targets(%[[T]]) : (!qillr.qreg<1>, !qillr.qreg<1>) -> () {
// CHECK-NEXT: ^bb0(%[[TARGET:[^:]+]]: !qillr.qreg<1>):
// CHECK-NEXT: qillr.X %[[TARGET]] : !qillr.qreg<1>
// CHECK-NEXT: }
func.func @nested() {
  %a = qillr.alloc : !qillr.qreg<2>
  %b = qillr.alloc : !qillr.qreg<4>
  qillr.broadcast (%a, %b) map affine_map<(i) -> (1, i)> : (!qillr.qreg<2>, !qillr.qreg<4>) {
  ^bb0(%fixed: !qillr.qreg<1>, %lane: !qillr.qreg<1>):
    qillr.broadcast (%fixed, %lane) map affine_map<(i) -> (0, i)> : (!qillr.qreg<1>, !qillr.qreg<1>) {
    ^bb0(%c: !qillr.qreg<1>, %t: !qillr.qreg<1>):
      qillr.ctrl (%c) targets(%t) : (!qillr.qreg<1>, !qillr.qreg<1>) -> () {
      ^bb0(%target: !qillr.qreg<1>):
        qillr.X %target : !qillr.qreg<1>
      }
    }
  }
  return
}

qillr.gate @g4(%a: !qillr.qreg<1>, %b: !qillr.qreg<1>, %c: !qillr.qreg<1>, %d: !qillr.qreg<1>) {
  qillr.CNOT %a, %b : !qillr.qreg<1>, !qillr.qreg<1>
  qillr.CNOT %c, %d : !qillr.qreg<1>, !qillr.qreg<1>
  qillr.return
}

// The OpenQASM mixed scalar/register example uses corresponding register lanes
// and fixed scalar references, preserving the local four-qubit call signature.
// CHECK-LABEL: func.func @qasm_four_arguments()
// CHECK: %[[QR0:.*]] = qillr.alloc : !qillr.qreg<1>
// CHECK: %[[QR1:.*]] = qillr.alloc : !qillr.qreg<3>
// CHECK: %[[QR2:.*]] = qillr.alloc : !qillr.qreg<2>
// CHECK: %[[QR3:.*]] = qillr.alloc : !qillr.qreg<3>
// CHECK: %[[SCALAR:.*]] = qillr.subview %[[QR2]][0] : !qillr.qreg<2> -> !qillr.qreg<1>
// CHECK: qillr.broadcast (%[[QR0]], %[[QR1]], %[[SCALAR]], %[[QR3]]) map #[[FOUR]] : (!qillr.qreg<1>, !qillr.qreg<3>, !qillr.qreg<1>, !qillr.qreg<3>) {
// CHECK-NEXT: ^bb0(%[[A:[^:]+]]: !qillr.qreg<1>, %[[B:[^:]+]]: !qillr.qreg<1>, %[[C:[^:]+]]: !qillr.qreg<1>, %[[D:[^:]+]]: !qillr.qreg<1>):
// CHECK-NEXT: qillr.call @g4(%[[A]], %[[B]], %[[C]], %[[D]]) : (!qillr.qreg<1>, !qillr.qreg<1>, !qillr.qreg<1>, !qillr.qreg<1>) -> ()
// CHECK-NEXT: }
func.func @qasm_four_arguments() {
  %qr0 = qillr.alloc : !qillr.qreg<1>
  %qr1 = qillr.alloc : !qillr.qreg<3>
  %qr2 = qillr.alloc : !qillr.qreg<2>
  %qr3 = qillr.alloc : !qillr.qreg<3>
  %scalar = qillr.subview %qr2[0] : !qillr.qreg<2> -> !qillr.qreg<1>
  qillr.broadcast (%qr0, %qr1, %scalar, %qr3) map affine_map<(i) -> (0, i, 0, i)> : (!qillr.qreg<1>, !qillr.qreg<3>, !qillr.qreg<1>, !qillr.qreg<3>) {
  ^bb0(%a: !qillr.qreg<1>, %b: !qillr.qreg<1>, %c: !qillr.qreg<1>, %d: !qillr.qreg<1>):
    qillr.call @g4(%a, %b, %c, %d) : (!qillr.qreg<1>, !qillr.qreg<1>, !qillr.qreg<1>, !qillr.qreg<1>) -> ()
  }
  return
}

// With all-constant access expressions, the operation applies its body once.
// Neither the full backing extent nor its maximum supplies a repetition count.
// CHECK-LABEL: func.func @scalar_selections()
// CHECK: qillr.broadcast {{.*}} map {{.*}} : (!qillr.qreg<2>, !qillr.qreg<5>) {
// CHECK-NEXT: ^bb0(%[[A:[^:]+]]: !qillr.qreg<1>, %[[B:[^:]+]]: !qillr.qreg<1>):
// CHECK-NEXT: qillr.CNOT %[[A]], %[[B]] : !qillr.qreg<1>, !qillr.qreg<1>
// CHECK-NEXT: }
func.func @scalar_selections() {
  %a = qillr.alloc : !qillr.qreg<2>
  %b = qillr.alloc : !qillr.qreg<5>
  qillr.broadcast (%a, %b) map affine_map<(i) -> (1, 3)> : (!qillr.qreg<2>, !qillr.qreg<5>) {
  ^bb0(%x: !qillr.qreg<1>, %y: !qillr.qreg<1>):
    qillr.CNOT %x, %y : !qillr.qreg<1>, !qillr.qreg<1>
  }
  return
}

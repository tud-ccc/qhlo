// RUN: quantum-opt %s --split-input-file --convert-qillr-to-quantum --convert-qillr-to-quantum --quantum-verify-linearity | FileCheck %s --implicit-check-not=qillr. --implicit-check-not=unrealized_conversion_cast
// RUN: quantum-opt %s --split-input-file --convert-qillr-to-quantum --convert-quantum-to-qillr | FileCheck %s --check-prefix=ROUNDTRIP --implicit-check-not=quantum.

// Callable and controlled-region state promotion.

// A caller precedes both private definitions. Its disjoint actuals establish
// the formal binding contract; no new noalias attribute is assumed.
// CHECK-LABEL: func.func @caller(
// CHECK-SAME: %[[THETA:[^:]+]]: f64, %[[PHI:[^:]+]]: f64)
// CHECK-NEXT: %[[Q:.*]] = quantum.alloc : !quantum.qubit<3>
// CHECK-NEXT: %[[S:.*]]:3 = quantum.split %[[Q]] : (!quantum.qubit<3>) -> (!quantum.qubit<1>, !quantum.qubit<1>, !quantum.qubit<1>)
// CHECK-NEXT: %[[C:.*]]:2 = quantum.call @mixed(%[[THETA]], %[[S]]#0, %[[PHI]], %[[S]]#2) : (f64, !quantum.qubit<1>, f64, !quantum.qubit<1>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
// CHECK-NEXT: %[[M:.*]] = quantum.merge %[[C]]#0, %[[S]]#1, %[[C]]#1 : (!quantum.qubit<1>, !quantum.qubit<1>, !quantum.qubit<1>) -> !quantum.qubit<3>
// CHECK-NEXT: quantum.dealloc %[[M]] : !quantum.qubit<3>
// CHECK-NEXT: return
// CHECK-LABEL: quantum.gate private @mixed(
// CHECK-SAME: %[[T:[^:]+]]: f64, %[[A:[^:]+]]: !quantum.qubit<1>, %[[P:[^:]+]]: f64, %[[B:[^:]+]]: !quantum.qubit<1>) -> (!quantum.qubit<1>, !quantum.qubit<1>) attributes {test.tag = "mixed"}
// CHECK-NEXT: %[[R:.*]] = quantum.Rz(%[[T]]) %[[A]] : !quantum.qubit<1>
// CHECK-NEXT: %[[Z:.*]] = quantum.Rz(%[[P]]) %[[B]] : !quantum.qubit<1>
// CHECK-NEXT: %[[F:.*]] = quantum.call @flip(%[[Z]]) : (!quantum.qubit<1>) -> !quantum.qubit<1>
// CHECK-NEXT: quantum.return %[[R]], %[[F]] : !quantum.qubit<1>, !quantum.qubit<1>
// CHECK-LABEL: quantum.gate private @flip(
// CHECK-SAME: %[[Q:[^:]+]]: !quantum.qubit<1>) -> !quantum.qubit<1>
// CHECK-NEXT: %[[X:.*]] = quantum.X %[[Q]] : !quantum.qubit<1>
// CHECK-NEXT: quantum.return %[[X]] : !quantum.qubit<1>
// CHECK-LABEL: func.func @empty_call()
// CHECK-NEXT: quantum.call @empty() : () -> ()
// CHECK-NEXT: return
// CHECK-LABEL: quantum.gate private @empty()
// CHECK-NEXT: quantum.return
// CHECK-LABEL: quantum.gate @unchanged(
// CHECK-SAME: %[[Q:[^:]+]]: !quantum.qubit<2>) -> !quantum.qubit<2>
// CHECK-NEXT: quantum.return %[[Q]] : !quantum.qubit<2>
// ROUNDTRIP-LABEL: func.func @caller(
// ROUNDTRIP-SAME: %[[T:[^:]+]]: f64, %[[P:[^:]+]]: f64)
// ROUNDTRIP-NEXT: %[[Q:.*]] = qillr.alloc : !qillr.qreg<3>
// ROUNDTRIP-NEXT: %[[A:.*]] = qillr.subview %[[Q]][0] : !qillr.qreg<3> -> !qillr.qreg<1>
// ROUNDTRIP-NEXT: %[[B:.*]] = qillr.subview %[[Q]][2] : !qillr.qreg<3> -> !qillr.qreg<1>
// ROUNDTRIP-NEXT: qillr.call @mixed(%[[T]], %[[A]], %[[P]], %[[B]]) : (f64, !qillr.qreg<1>, f64, !qillr.qreg<1>) -> ()
// ROUNDTRIP-NEXT: qillr.dealloc %[[Q]] : !qillr.qreg<3>

func.func @caller(%theta: f64, %phi: f64) {
  %q = qillr.alloc : !qillr.qreg<3>
  %a = qillr.subview %q[0] : !qillr.qreg<3> -> !qillr.qreg<1>
  %b = qillr.subview %q[2] : !qillr.qreg<3> -> !qillr.qreg<1>
  qillr.call @mixed(%theta, %a, %phi, %b) : (f64, !qillr.qreg<1>, f64, !qillr.qreg<1>) -> ()
  qillr.dealloc %q : !qillr.qreg<3>
  return
}
qillr.gate private @mixed(%theta: f64, %a: !qillr.qreg<1>, %phi: f64, %b: !qillr.qreg<1>) attributes {test.tag = "mixed"} {
  qillr.Rz(%theta) %a : !qillr.qreg<1>
  qillr.Rz(%phi) %b : !qillr.qreg<1>
  qillr.call @flip(%b) : (!qillr.qreg<1>) -> ()
  qillr.return
}
qillr.gate private @flip(%q: !qillr.qreg<1>) {
  qillr.X %q : !qillr.qreg<1>
  qillr.return
}
func.func @empty_call() {
  qillr.call @empty() : () -> ()
  return
}
qillr.gate private @empty() { qillr.return }
// A single borrowed formal needs no inter-formal disjointness proof.
qillr.gate @unchanged(%q: !qillr.qreg<2>) { qillr.return }

// -----

// Callable and controlled-region state promotion.

// One formal spans two roots; a later call uses a reversed, strided alias
// constructed before the first call. Both must observe the latest root states.
// CHECK-LABEL: func.func @selected_calls()
// CHECK-NEXT: %[[A:.*]] = quantum.alloc : !quantum.qubit<3>
// CHECK-NEXT: %[[B:.*]] = quantum.alloc : !quantum.qubit<2>
// CHECK-NEXT: %[[AS:.*]]:2 = quantum.split %[[A]] : (!quantum.qubit<3>) -> (!quantum.qubit<2>, !quantum.qubit<1>)
// CHECK-NEXT: %[[BS:.*]]:2 = quantum.split %[[B]] : (!quantum.qubit<2>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
// CHECK-NEXT: %[[ARG:.*]] = quantum.merge %[[AS]]#1, %[[BS]]#1 : (!quantum.qubit<1>, !quantum.qubit<1>) -> !quantum.qubit<2>
// CHECK-NEXT: %[[C:.*]] = quantum.call @touch(%[[ARG]]) : (!quantum.qubit<2>) -> !quantum.qubit<2>
// CHECK-NEXT: %[[CS:.*]]:2 = quantum.split %[[C]] : (!quantum.qubit<2>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
// CHECK-NEXT: %[[AM:.*]] = quantum.merge %[[AS]]#0, %[[CS]]#0 : (!quantum.qubit<2>, !quantum.qubit<1>) -> !quantum.qubit<3>
// CHECK-NEXT: %[[BM:.*]] = quantum.merge %[[BS]]#0, %[[CS]]#1 : (!quantum.qubit<1>, !quantum.qubit<1>) -> !quantum.qubit<2>
// CHECK-NEXT: %[[S:.*]]:3 = quantum.split %[[AM]] : (!quantum.qubit<3>) -> (!quantum.qubit<1>, !quantum.qubit<1>, !quantum.qubit<1>)
// CHECK-NEXT: %[[REV:.*]] = quantum.merge %[[S]]#2, %[[S]]#0 : (!quantum.qubit<1>, !quantum.qubit<1>) -> !quantum.qubit<2>
// CHECK-NEXT: %[[D:.*]] = quantum.call @touch(%[[REV]]) : (!quantum.qubit<2>) -> !quantum.qubit<2>
// CHECK-NEXT: %[[DS:.*]]:2 = quantum.split %[[D]] : (!quantum.qubit<2>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
// CHECK-NEXT: %[[END:.*]] = quantum.merge %[[DS]]#1, %[[S]]#1, %[[DS]]#0 : (!quantum.qubit<1>, !quantum.qubit<1>, !quantum.qubit<1>) -> !quantum.qubit<3>
// CHECK-NEXT: quantum.dealloc %[[END]] : !quantum.qubit<3>
// CHECK-NEXT: quantum.dealloc %[[BM]] : !quantum.qubit<2>
// CHECK-LABEL: quantum.gate private @touch(
// CHECK-SAME: %[[Q:[^:]+]]: !quantum.qubit<2>) -> !quantum.qubit<2>
// CHECK-NEXT: %[[H:.*]] = quantum.H %[[Q]] : !quantum.qubit<2>
// CHECK-NEXT: quantum.return %[[H]] : !quantum.qubit<2>
// ROUNDTRIP-LABEL: func.func @selected_calls()
// ROUNDTRIP-NEXT: %[[A:.*]] = qillr.alloc : !qillr.qreg<3>
// ROUNDTRIP-NEXT: %[[B:.*]] = qillr.alloc : !qillr.qreg<2>
// ROUNDTRIP-NEXT: %[[A2:.*]] = qillr.subview %[[A]][2] : !qillr.qreg<3> -> !qillr.qreg<1>
// ROUNDTRIP-NEXT: %[[B1:.*]] = qillr.subview %[[B]][1] : !qillr.qreg<2> -> !qillr.qreg<1>
// ROUNDTRIP-NEXT: %[[BOTH:.*]] = qillr.concat %[[A2]], %[[B1]] : (!qillr.qreg<1>, !qillr.qreg<1>) -> !qillr.qreg<2>
// ROUNDTRIP-NEXT: qillr.call @touch(%[[BOTH]]) : (!qillr.qreg<2>) -> ()
// ROUNDTRIP-NEXT: %[[REV:.*]] = qillr.subview %[[A]][2] [0] [-2] : !qillr.qreg<3> -> !qillr.qreg<2>
// ROUNDTRIP-NEXT: qillr.call @touch(%[[REV]]) : (!qillr.qreg<2>) -> ()
// ROUNDTRIP-NEXT: qillr.dealloc %[[A]] : !qillr.qreg<3>
// ROUNDTRIP-NEXT: qillr.dealloc %[[B]] : !qillr.qreg<2>

func.func @selected_calls() {
  %a = qillr.alloc : !qillr.qreg<3>
  %b = qillr.alloc : !qillr.qreg<2>
  %a2 = qillr.subview %a[2] : !qillr.qreg<3> -> !qillr.qreg<1>
  %b1 = qillr.subview %b[1] : !qillr.qreg<2> -> !qillr.qreg<1>
  %both = qillr.concat %a2, %b1 : (!qillr.qreg<1>, !qillr.qreg<1>) -> !qillr.qreg<2>
  %reverse = qillr.subview %a[2] [0] [-2] : !qillr.qreg<3> -> !qillr.qreg<2>
  qillr.call @touch(%both) : (!qillr.qreg<2>) -> ()
  qillr.call @touch(%reverse) : (!qillr.qreg<2>) -> ()
  qillr.dealloc %a : !qillr.qreg<3>
  qillr.dealloc %b : !qillr.qreg<2>
  return
}
qillr.gate private @touch(%q: !qillr.qreg<2>) {
  qillr.H %q : !qillr.qreg<2>
  qillr.return
}

// -----

// Callable and controlled-region state promotion.

// A selected control and concatenated target share one root. The body has
// separate borrowed bindings, a call, nested control, and a classical capture.
// CHECK-LABEL: qpu.module @program
// CHECK: qpu.circuit @controlled(
// CHECK-SAME: %[[ANGLE:[^:]+]]: f64)
// CHECK-NEXT: %[[Q:.*]] = quantum.alloc : !quantum.qubit<4>
// CHECK-NEXT: %[[S:.*]]:4 = quantum.split %[[Q]] : (!quantum.qubit<4>) -> (!quantum.qubit<1>, !quantum.qubit<1>, !quantum.qubit<1>, !quantum.qubit<1>)
// CHECK-NEXT: %[[ARG:.*]] = quantum.merge %[[S]]#3, %[[S]]#1 : (!quantum.qubit<1>, !quantum.qubit<1>) -> !quantum.qubit<2>
// CHECK-NEXT: %[[OUT:.*]]:2 = quantum.ctrl (%[[S]]#0, %[[ARG]]) : (!quantum.qubit<1>, !quantum.qubit<2>) -> (!quantum.qubit<1>, !quantum.qubit<2>) {
// CHECK-NEXT: ^bb0(%[[T:[^:]+]]: !quantum.qubit<2>):
// CHECK-NEXT: %[[TS:.*]]:2 = quantum.split %[[T]] : (!quantum.qubit<2>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
// CHECK-NEXT: %[[F:.*]] = quantum.call @flip(%[[TS]]#0) : (!quantum.qubit<1>) -> !quantum.qubit<1>
// CHECK-NEXT: %[[TM:.*]] = quantum.merge %[[F]], %[[TS]]#1 : (!quantum.qubit<1>, !quantum.qubit<1>) -> !quantum.qubit<2>
// CHECK-NEXT: %[[NS:.*]]:2 = quantum.split %[[TM]] : (!quantum.qubit<2>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
// CHECK-NEXT: %[[N:.*]]:2 = quantum.ctrl (%[[NS]]#0, %[[NS]]#1) : (!quantum.qubit<1>, !quantum.qubit<1>) -> (!quantum.qubit<1>, !quantum.qubit<1>) {
// CHECK-NEXT: ^bb0(%[[I:[^:]+]]: !quantum.qubit<1>):
// CHECK-NEXT: %[[X:.*]] = quantum.X %[[I]] : !quantum.qubit<1>
// CHECK-NEXT: quantum.yield %[[X]] : !quantum.qubit<1>
// CHECK-NEXT: }
// CHECK-NEXT: %[[NM:.*]] = quantum.merge %[[N]]#0, %[[N]]#1 : (!quantum.qubit<1>, !quantum.qubit<1>) -> !quantum.qubit<2>
// CHECK-NEXT: %[[R:.*]] = quantum.Rz(%[[ANGLE]]) %[[NM]] : !quantum.qubit<2>
// CHECK-NEXT: quantum.yield %[[R]] : !quantum.qubit<2>
// CHECK-NEXT: }
// CHECK-NEXT: %[[OS:.*]]:2 = quantum.split %[[OUT]]#1 : (!quantum.qubit<2>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
// CHECK-NEXT: %[[M:.*]] = quantum.merge %[[OUT]]#0, %[[OS]]#1, %[[S]]#2, %[[OS]]#0 : (!quantum.qubit<1>, !quantum.qubit<1>, !quantum.qubit<1>, !quantum.qubit<1>) -> !quantum.qubit<4>
// CHECK-NEXT: %[[CS:.*]]:2 = quantum.split %[[M]] : (!quantum.qubit<4>) -> (!quantum.qubit<1>, !quantum.qubit<3>)
// CHECK-NEXT: %[[CX:.*]] = quantum.X %[[CS]]#0 : !quantum.qubit<1>
// CHECK-NEXT: %[[END:.*]] = quantum.merge %[[CX]], %[[CS]]#1 : (!quantum.qubit<1>, !quantum.qubit<3>) -> !quantum.qubit<4>
// CHECK-NEXT: quantum.dealloc %[[END]] : !quantum.qubit<4>
// CHECK-NEXT: qpu.return
// CHECK: quantum.gate private @flip(
// CHECK-SAME: %[[Q:[^:]+]]: !quantum.qubit<1>) -> !quantum.qubit<1>
// CHECK-NEXT: %[[F:.*]] = quantum.X %[[Q]] : !quantum.qubit<1>
// CHECK-NEXT: quantum.return %[[F]] : !quantum.qubit<1>
// CHECK-LABEL: func.func @host(
// CHECK-SAME: %[[A:[^:]+]]: f64)
// CHECK-NEXT: qpu.execute @program::@controlled ins (%[[A]] : f64) outs ()
// CHECK-NEXT: return
// CHECK-LABEL: func.func @multiple_bindings()
// CHECK-NEXT: %[[Q:.*]] = quantum.alloc : !quantum.qubit<6>
// CHECK-NEXT: %[[S:.*]]:5 = quantum.split %[[Q]] : (!quantum.qubit<6>) -> (!quantum.qubit<1>, !quantum.qubit<1>, !quantum.qubit<1>, !quantum.qubit<2>, !quantum.qubit<1>)
// CHECK-NEXT: %[[C:.*]]:4 = quantum.ctrl (%[[S]]#0, %[[S]]#1, %[[S]]#2, %[[S]]#3) {nctrls = 2 : index} : (!quantum.qubit<1>, !quantum.qubit<1>, !quantum.qubit<1>, !quantum.qubit<2>) -> (!quantum.qubit<1>, !quantum.qubit<1>, !quantum.qubit<1>, !quantum.qubit<2>) {
// CHECK-NEXT: ^bb0(%[[A:[^:]+]]: !quantum.qubit<1>, %[[B:[^:]+]]: !quantum.qubit<2>):
// CHECK-NEXT: %[[X:.*]] = quantum.X %[[A]] : !quantum.qubit<1>
// CHECK-NEXT: %[[H:.*]] = quantum.H %[[B]] : !quantum.qubit<2>
// CHECK-NEXT: quantum.yield %[[X]], %[[H]] : !quantum.qubit<1>, !quantum.qubit<2>
// CHECK-NEXT: }
// CHECK-NEXT: %[[M:.*]] = quantum.merge %[[C]]#0, %[[C]]#1, %[[C]]#2, %[[C]]#3, %[[S]]#4 : (!quantum.qubit<1>, !quantum.qubit<1>, !quantum.qubit<1>, !quantum.qubit<2>, !quantum.qubit<1>) -> !quantum.qubit<6>
// CHECK-NEXT: quantum.dealloc %[[M]] : !quantum.qubit<6>
// CHECK-LABEL: func.func @unchanged_target()
// CHECK-NEXT: %[[Q:.*]] = quantum.alloc : !quantum.qubit<2>
// CHECK-NEXT: %[[S:.*]]:2 = quantum.split %[[Q]] : (!quantum.qubit<2>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
// CHECK-NEXT: %[[C:.*]]:2 = quantum.ctrl (%[[S]]#0, %[[S]]#1) : (!quantum.qubit<1>, !quantum.qubit<1>) -> (!quantum.qubit<1>, !quantum.qubit<1>) {
// CHECK-NEXT: ^bb0(%[[T:[^:]+]]: !quantum.qubit<1>):
// CHECK-NEXT: quantum.yield %[[T]] : !quantum.qubit<1>
// CHECK-NEXT: }
// CHECK-NEXT: %[[M:.*]] = quantum.merge %[[C]]#0, %[[C]]#1 : (!quantum.qubit<1>, !quantum.qubit<1>) -> !quantum.qubit<2>
// CHECK-NEXT: quantum.dealloc %[[M]] : !quantum.qubit<2>
// CHECK-LABEL: func.func @no_targets()
// CHECK-NEXT: %[[Q:.*]] = quantum.alloc : !quantum.qubit<1>
// CHECK-NEXT: %[[C:.*]] = quantum.ctrl (%[[Q]]) : (!quantum.qubit<1>) -> !quantum.qubit<1> {
// CHECK-NEXT: quantum.yield
// CHECK-NEXT: }
// CHECK-NEXT: quantum.dealloc %[[C]] : !quantum.qubit<1>
// ROUNDTRIP-LABEL: qpu.module @program
// ROUNDTRIP: qpu.circuit @controlled(
// ROUNDTRIP-SAME: %[[ANGLE:[^:]+]]: f64)
// ROUNDTRIP: %[[Q:.*]] = qillr.alloc : !qillr.qreg<4>
// ROUNDTRIP: %[[CONTROL:.*]] = qillr.subview %[[Q]][0] : !qillr.qreg<4> -> !qillr.qreg<1>
// ROUNDTRIP: %[[TARGET:.*]] = qillr.subview %[[Q]][3] [1] [-2] : !qillr.qreg<4> -> !qillr.qreg<2>
// ROUNDTRIP: qillr.ctrl (%[[CONTROL]]) targets(%[[TARGET]]) : (!qillr.qreg<1>, !qillr.qreg<2>) -> () {
// ROUNDTRIP: qillr.call @flip(%{{.*}}) : (!qillr.qreg<1>) -> ()
// ROUNDTRIP: qillr.ctrl (%{{.*}}) targets(%{{.*}}) : (!qillr.qreg<1>, !qillr.qreg<1>) -> () {
// ROUNDTRIP: qillr.X %{{.*}} : !qillr.qreg<1>
// ROUNDTRIP: qillr.Rz(%[[ANGLE]]) %{{.*}} : !qillr.qreg<2>
// ROUNDTRIP-LABEL: func.func @host(
// ROUNDTRIP-SAME: %[[A:[^:]+]]: f64)
// ROUNDTRIP-NEXT: qpu.execute @program::@controlled ins (%[[A]] : f64) outs ()

qpu.module @program {
  qpu.circuit @controlled(%angle: f64) {
    %q = qillr.alloc : !qillr.qreg<4>
    %c = qillr.subview %q[0] : !qillr.qreg<4> -> !qillr.qreg<1>
    %q3 = qillr.subview %q[3] : !qillr.qreg<4> -> !qillr.qreg<1>
    %q1 = qillr.subview %q[1] : !qillr.qreg<4> -> !qillr.qreg<1>
    %target = qillr.concat %q3, %q1 : (!qillr.qreg<1>, !qillr.qreg<1>) -> !qillr.qreg<2>
    qillr.ctrl (%c) targets(%target) : (!qillr.qreg<1>, !qillr.qreg<2>) -> () {
    ^bb0(%t: !qillr.qreg<2>):
      %first = qillr.subview %t[0] : !qillr.qreg<2> -> !qillr.qreg<1>
      %second = qillr.subview %t[1] : !qillr.qreg<2> -> !qillr.qreg<1>
      qillr.call @flip(%first) : (!qillr.qreg<1>) -> ()
      qillr.ctrl (%first) targets(%second) : (!qillr.qreg<1>, !qillr.qreg<1>) -> () {
      ^bb0(%inner: !qillr.qreg<1>):
        qillr.X %inner : !qillr.qreg<1>
      }
      qillr.Rz(%angle) %t : !qillr.qreg<2>
    }
    qillr.X %c : !qillr.qreg<1>
    qillr.dealloc %q : !qillr.qreg<4>
    qpu.return
  }
  qillr.gate private @flip(%q: !qillr.qreg<1>) {
    qillr.X %q : !qillr.qreg<1>
    qillr.return
  }
}
func.func @host(%angle: f64) {
  qpu.execute @program::@controlled ins(%angle : f64) outs()
  return
}
func.func @multiple_bindings() {
  %q = qillr.alloc : !qillr.qreg<6>
  %c0 = qillr.subview %q[0] : !qillr.qreg<6> -> !qillr.qreg<1>
  %c1 = qillr.subview %q[1] : !qillr.qreg<6> -> !qillr.qreg<1>
  %a = qillr.subview %q[2] : !qillr.qreg<6> -> !qillr.qreg<1>
  %b = qillr.subview %q[3] [4] : !qillr.qreg<6> -> !qillr.qreg<2>
  qillr.ctrl (%c0, %c1) targets(%a, %b) : (!qillr.qreg<1>, !qillr.qreg<1>, !qillr.qreg<1>, !qillr.qreg<2>) -> () {
  ^bb0(%x: !qillr.qreg<1>, %y: !qillr.qreg<2>):
    qillr.X %x : !qillr.qreg<1>
    qillr.H %y : !qillr.qreg<2>
  }
  qillr.dealloc %q : !qillr.qreg<6>
  return
}
func.func @unchanged_target() {
  %q = qillr.alloc : !qillr.qreg<2>
  %c = qillr.subview %q[0] : !qillr.qreg<2> -> !qillr.qreg<1>
  %t = qillr.subview %q[1] : !qillr.qreg<2> -> !qillr.qreg<1>
  qillr.ctrl (%c) targets(%t) : (!qillr.qreg<1>, !qillr.qreg<1>) -> () {
  ^bb0(%arg: !qillr.qreg<1>):
  }
  qillr.dealloc %q : !qillr.qreg<2>
  return
}
func.func @no_targets() {
  %q = qillr.alloc : !qillr.qreg<1>
  qillr.ctrl (%q) targets() : (!qillr.qreg<1>) -> () {
  }
  qillr.dealloc %q : !qillr.qreg<1>
  return
}

// -----

// Region conversion cleans up owned roots and unused reference DAGs.
// CHECK-LABEL: quantum.gate @regions(
// CHECK-SAME: %[[ANGLE:[^:]+]]: f64, %[[Q:[^:]+]]: !quantum.qubit<3>) -> !quantum.qubit<3>
// CHECK: %[[SCRATCH:.*]] = quantum.alloc : !quantum.qubit<2>
// CHECK: quantum.dealloc %{{.*}} : !quantum.qubit<2>
// CHECK: quantum.ctrl (%{{.*}}, %{{.*}}) : (!quantum.qubit<1>, !quantum.qubit<2>) -> (!quantum.qubit<1>, !quantum.qubit<2>) {
// CHECK: quantum.ctrl (%{{.*}}, %{{.*}}) : (!quantum.qubit<1>, !quantum.qubit<1>) -> (!quantum.qubit<1>, !quantum.qubit<1>) {
// CHECK: quantum.Rz(%[[ANGLE]]) %{{.*}} : !quantum.qubit<1>
// CHECK: %[[X:.*]] = quantum.X %{{.*}} : !quantum.qubit<3>
// CHECK: quantum.return %[[X]] : !quantum.qubit<3>
// CHECK-LABEL: quantum.gate @unchanged(
// CHECK-SAME: %[[Q:[^:]+]]: !quantum.qubit<1>) -> !quantum.qubit<1>
// CHECK-NEXT: quantum.return %[[Q]] : !quantum.qubit<1>
// CHECK-LABEL: quantum.gate @empty()
// CHECK-NEXT: quantum.return
module {
  qillr.gate @regions(%angle: f64, %q: !qillr.qreg<3>) {
    %scratch = qillr.alloc : !qillr.qreg<2>
    %scratch_view = qillr.subview %scratch[0] : !qillr.qreg<2> -> !qillr.qreg<1>
    qillr.X %scratch_view : !qillr.qreg<1>
    qillr.dealloc %scratch : !qillr.qreg<2>
    %c = qillr.subview %q[0] : !qillr.qreg<3> -> !qillr.qreg<1>
    %t = qillr.subview %q[1] [2] : !qillr.qreg<3> -> !qillr.qreg<2>
    qillr.ctrl (%c) targets(%t) : (!qillr.qreg<1>, !qillr.qreg<2>) -> () {
    ^bb0(%target: !qillr.qreg<2>):
      %first = qillr.subview %target[0] : !qillr.qreg<2> -> !qillr.qreg<1>
      %second = qillr.subview %target[1] : !qillr.qreg<2> -> !qillr.qreg<1>
      %unused = qillr.concat %second, %first : (!qillr.qreg<1>, !qillr.qreg<1>) -> !qillr.qreg<2>
      qillr.ctrl (%first) targets(%second) : (!qillr.qreg<1>, !qillr.qreg<1>) -> () {
      ^bb0(%inner: !qillr.qreg<1>):
        %identity = qillr.subview %inner[0] : !qillr.qreg<1> -> !qillr.qreg<1>
        qillr.Rz(%angle) %identity : !qillr.qreg<1>
      }
    }
    qillr.X %q : !qillr.qreg<3>
    qillr.return
  }
  qillr.gate @unchanged(%q: !qillr.qreg<1>) { qillr.return }
  qillr.gate @empty() { qillr.return }
}

// -----

// Repeated invocations must neither retain state across functions nor
// re-promote the already converted module.
// CHECK-LABEL: func.func @first()
// CHECK-NEXT: %[[Q:.*]] = quantum.alloc : !quantum.qubit<2>
// CHECK-NEXT: %[[H:.*]] = quantum.H %[[Q]] : !quantum.qubit<2>
// CHECK-NEXT: quantum.dealloc %[[H]] : !quantum.qubit<2>
// CHECK-NEXT: return
// CHECK-LABEL: func.func @second()
// CHECK-NEXT: %[[Q:.*]] = quantum.alloc : !quantum.qubit<1>
// CHECK-NEXT: %[[X:.*]] = quantum.X %[[Q]] : !quantum.qubit<1>
// CHECK-NEXT: quantum.dealloc %[[X]] : !quantum.qubit<1>
// CHECK-NEXT: return
module {
  func.func @first() {
    %q = qillr.alloc : !qillr.qreg<2>
    qillr.H %q : !qillr.qreg<2>
    qillr.dealloc %q : !qillr.qreg<2>
    return
  }
  func.func @second() {
    %q = qillr.alloc : !qillr.qreg<1>
    qillr.X %q : !qillr.qreg<1>
    qillr.dealloc %q : !qillr.qreg<1>
    return
  }
}

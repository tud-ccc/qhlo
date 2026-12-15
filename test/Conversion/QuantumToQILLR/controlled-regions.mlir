// RUN: quantum-opt %s --convert-quantum-to-qillr | FileCheck %s
// RUN: quantum-opt %s --convert-quantum-to-qillr | quantum-opt | FileCheck %s

// CHECK-LABEL: func.func @selected_targets(
// CHECK-SAME: %[[ANGLE:[^:]+]]: f64)
// CHECK: %[[C:.*]] = qillr.alloc : !qillr.qreg<2>
// CHECK: %[[A:.*]] = qillr.alloc : !qillr.qreg<4>
// CHECK: %[[B:.*]] = qillr.alloc : !qillr.qreg<2>
// CHECK: %[[C0:.*]] = qillr.subview %[[C]][0] : !qillr.qreg<2> -> !qillr.qreg<1>
// CHECK: %[[C1:.*]] = qillr.subview %[[C]][1] : !qillr.qreg<2> -> !qillr.qreg<1>
// CHECK: %[[TAIL:.*]] = qillr.subview %[[A]][2] [3] : !qillr.qreg<4> -> !qillr.qreg<2>
// CHECK: %[[TARGETS:.*]] = qillr.concat %[[TAIL]], %[[B]] : (!qillr.qreg<2>, !qillr.qreg<2>) -> !qillr.qreg<4>
// CHECK: qillr.ctrl (%[[C0]], %[[C1]]) targets(%[[TARGETS]]) : (!qillr.qreg<1>, !qillr.qreg<1>, !qillr.qreg<4>) -> () {
// CHECK-NEXT: ^bb0(%[[TARGET:[^:]+]]: !qillr.qreg<4>):
// CHECK-NEXT: qillr.Rz(%[[ANGLE]]) %[[TARGET]] : !qillr.qreg<4>
// CHECK-NEXT: }
// CHECK: qillr.X %[[C]] : !qillr.qreg<2>
// CHECK: %[[TAIL2:.*]] = qillr.subview %[[A]][2] [3] : !qillr.qreg<4> -> !qillr.qreg<2>
// CHECK: %[[AFTER:.*]] = qillr.concat %[[TAIL2]], %[[B]] : (!qillr.qreg<2>, !qillr.qreg<2>) -> !qillr.qreg<4>
// CHECK: qillr.H %[[AFTER]] : !qillr.qreg<4>
// CHECK-LABEL: func.func @nested(
// CHECK-SAME: %[[C:[^:]+]]: !qillr.qreg<1>, %[[Q:[^:]+]]: !qillr.qreg<2>)
// CHECK: qillr.ctrl (%[[C]]) targets(%[[Q]])
// CHECK: ^bb0(%[[OUTER:[^:]+]]: !qillr.qreg<2>):
// CHECK: %[[LO:.*]] = qillr.subview %[[OUTER]][0] : !qillr.qreg<2> -> !qillr.qreg<1>
// CHECK: %[[HI:.*]] = qillr.subview %[[OUTER]][1] : !qillr.qreg<2> -> !qillr.qreg<1>
// CHECK: qillr.ctrl (%[[LO]]) targets(%[[HI]]) : (!qillr.qreg<1>, !qillr.qreg<1>) -> () {
// CHECK: ^bb0(%[[INNER:[^:]+]]: !qillr.qreg<1>):
// CHECK-NEXT: qillr.X %[[INNER]] : !qillr.qreg<1>
// CHECK-LABEL: func.func @no_targets(
// CHECK-SAME: %[[C:[^:]+]]: !qillr.qreg<1>)
// CHECK: qillr.ctrl (%[[C]]) targets()
// CHECK-NEXT: }
// CHECK-LABEL: func.func @multiple_targets(
// CHECK-SAME: %[[C:[^:]+]]: !qillr.qreg<1>, %[[A:[^:]+]]: !qillr.qreg<1>, %[[B:[^:]+]]: !qillr.qreg<2>)
// CHECK: qillr.ctrl (%[[C]]) targets(%[[A]], %[[B]])
// CHECK: ^bb0(%[[X:[^:]+]]: !qillr.qreg<1>, %[[Y:[^:]+]]: !qillr.qreg<2>):
// CHECK-NEXT: qillr.call @flip(%[[X]]) : (!qillr.qreg<1>) -> ()
// CHECK-NEXT: %[[Y0:.*]] = qillr.subview %[[Y]][0] : !qillr.qreg<2> -> !qillr.qreg<1>
// CHECK-NEXT: qillr.CNOT %[[X]], %[[Y0]] : !qillr.qreg<1>, !qillr.qreg<1>
// CHECK-LABEL: qillr.gate @controlled_flip(
// CHECK-SAME: %[[C:[^:]+]]: !qillr.qreg<1>, %[[Q:[^:]+]]: !qillr.qreg<1>)
// CHECK-NEXT: qillr.ctrl (%[[C]]) targets(%[[Q]])
// CHECK: ^bb0(%[[T:[^:]+]]: !qillr.qreg<1>):
// CHECK-NEXT: qillr.X %[[T]] : !qillr.qreg<1>
// CHECK-NEXT: }




// Controls select scalar qubits; concatenated targets bind one logical argument.
func.func @selected_targets(%angle: f64) {
  %c = quantum.alloc : !quantum.qubit<2>
  %c0, %c1 = quantum.split %c : (!quantum.qubit<2>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
  %a = quantum.alloc : !quantum.qubit<4>
  %b = quantum.alloc : !quantum.qubit<2>
  %head, %tail = quantum.split %a : (!quantum.qubit<4>) -> (!quantum.qubit<2>, !quantum.qubit<2>)
  %target = quantum.merge %tail, %b : (!quantum.qubit<2>, !quantum.qubit<2>) -> !quantum.qubit<4>
  %r:3 = quantum.ctrl (%c0, %c1, %target) {nctrls = 2 : index} : (!quantum.qubit<1>, !quantum.qubit<1>, !quantum.qubit<4>) -> (!quantum.qubit<1>, !quantum.qubit<1>, !quantum.qubit<4>) {
  ^bb0(%q: !quantum.qubit<4>):
    %z = quantum.Rz(%angle) %q : !quantum.qubit<4>
    quantum.yield %z : !quantum.qubit<4>
  }
  %controls = quantum.merge %r#0, %r#1 : (!quantum.qubit<1>, !quantum.qubit<1>) -> !quantum.qubit<2>
  %x = quantum.X %controls : !quantum.qubit<2>
  %h = quantum.H %r#2 : !quantum.qubit<4>
  return
}

// Nested control remains coherent and threads target storage through both bodies.
func.func @nested(%c: !quantum.qubit<1>, %q: !quantum.qubit<2>) {
  %r:2 = quantum.ctrl (%c, %q) : (!quantum.qubit<1>, !quantum.qubit<2>) -> (!quantum.qubit<1>, !quantum.qubit<2>) {
  ^bb0(%outer: !quantum.qubit<2>):
    %a, %b = quantum.split %outer : (!quantum.qubit<2>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
    %s:2 = quantum.ctrl (%a, %b) : (!quantum.qubit<1>, !quantum.qubit<1>) -> (!quantum.qubit<1>, !quantum.qubit<1>) {
    ^bb0(%inner: !quantum.qubit<1>):
      %x = quantum.X %inner : !quantum.qubit<1>
      quantum.yield %x : !quantum.qubit<1>
    }
    %joined = quantum.merge %s#0, %s#1 : (!quantum.qubit<1>, !quantum.qubit<1>) -> !quantum.qubit<2>
    quantum.yield %joined : !quantum.qubit<2>
  }
  return
}

func.func @no_targets(%c: !quantum.qubit<1>) {
  %r = quantum.ctrl (%c) : (!quantum.qubit<1>) -> !quantum.qubit<1> {
    quantum.yield
  }
  return
}

// Custom calls remain inside the controlled region; target bindings stay separate.
"quantum.gate"() <{sym_name = "flip", function_type = (!quantum.qubit<1>) -> !quantum.qubit<1>}> ({
^bb0(%q: !quantum.qubit<1>):
  %x = quantum.X %q : !quantum.qubit<1>
  quantum.return %x : !quantum.qubit<1>
}) : () -> ()

func.func @multiple_targets(%c: !quantum.qubit<1>, %a: !quantum.qubit<1>, %b: !quantum.qubit<2>) {
  %r:3 = quantum.ctrl (%c, %a, %b) : (!quantum.qubit<1>, !quantum.qubit<1>, !quantum.qubit<2>) -> (!quantum.qubit<1>, !quantum.qubit<1>, !quantum.qubit<2>) {
  ^bb0(%x: !quantum.qubit<1>, %y: !quantum.qubit<2>):
    %f = "quantum.call"(%x) <{callee = @flip}> : (!quantum.qubit<1>) -> !quantum.qubit<1>
    %y0, %y1 = quantum.split %y : (!quantum.qubit<2>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
    %s:2 = "quantum.CNOT"(%f, %y0) : (!quantum.qubit<1>, !quantum.qubit<1>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
    %joined = quantum.merge %s#1, %y1 : (!quantum.qubit<1>, !quantum.qubit<1>) -> !quantum.qubit<2>
    quantum.yield %s#0, %joined : !quantum.qubit<1>, !quantum.qubit<2>
  }
  return
}

// Controlled regions also lower inside preserved gate definitions.
"quantum.gate"() <{sym_name = "controlled_flip", function_type = (!quantum.qubit<1>, !quantum.qubit<1>) -> (!quantum.qubit<1>, !quantum.qubit<1>) }> ({
^bb0(%c: !quantum.qubit<1>, %q: !quantum.qubit<1>):
  %r:2 = quantum.ctrl (%c, %q) : (!quantum.qubit<1>, !quantum.qubit<1>) -> (!quantum.qubit<1>, !quantum.qubit<1>) {
  ^bb0(%t: !quantum.qubit<1>):
    %x = quantum.X %t : !quantum.qubit<1>
    quantum.yield %x : !quantum.qubit<1>
  }
  quantum.return %r#0, %r#1 : !quantum.qubit<1>, !quantum.qubit<1>
}) : () -> ()

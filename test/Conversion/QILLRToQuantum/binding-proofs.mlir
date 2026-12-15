// RUN: quantum-opt %s --convert-qillr-to-quantum --quantum-verify-linearity | FileCheck %s --implicit-check-not=qillr. --implicit-check-not=unrealized_conversion_cast

// Deliberately reverse call-graph order. The proof of @outer's two formals
// comes from its caller, and then establishes @inner's entry contract.
// A concat of distinct borrowed roots also needs that entry contract.
// CHECK-LABEL: quantum.gate private @inner(
// CHECK-SAME: %[[A:[^:]+]]: !quantum.qubit<1>, %[[B:[^:]+]]: !quantum.qubit<1>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
// CHECK-NEXT: %[[M:.*]] = quantum.merge %[[B]], %[[A]] : (!quantum.qubit<1>, !quantum.qubit<1>) -> !quantum.qubit<2>
// CHECK-NEXT: %[[H:.*]] = quantum.H %[[M]] : !quantum.qubit<2>
// CHECK-NEXT: %[[S:.*]]:2 = quantum.split %[[H]] : (!quantum.qubit<2>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
// CHECK-NEXT: quantum.return %[[S]]#1, %[[S]]#0 : !quantum.qubit<1>, !quantum.qubit<1>
qillr.gate private @inner(%a: !qillr.qreg<1>, %b: !qillr.qreg<1>) {
  %view = qillr.concat %b, %a : (!qillr.qreg<1>, !qillr.qreg<1>) -> !qillr.qreg<2>
  qillr.H %view : !qillr.qreg<2>
  qillr.return
}
// CHECK-LABEL: quantum.gate private @outer(
// CHECK-SAME: %[[A:[^:]+]]: !quantum.qubit<1>, %[[B:[^:]+]]: !quantum.qubit<1>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
// CHECK-NEXT: %[[C:.*]]:2 = quantum.call @inner(%[[A]], %[[B]]) : (!quantum.qubit<1>, !quantum.qubit<1>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
// CHECK-NEXT: quantum.return %[[C]]#0, %[[C]]#1 : !quantum.qubit<1>, !quantum.qubit<1>
qillr.gate private @outer(%a: !qillr.qreg<1>, %b: !qillr.qreg<1>) {
  qillr.call @inner(%a, %b) : (!qillr.qreg<1>, !qillr.qreg<1>) -> ()
  qillr.return
}
// CHECK-LABEL: func.func @entry()
// CHECK-NEXT: %[[Q:.*]] = quantum.alloc : !quantum.qubit<2>
// CHECK-NEXT: %[[S:.*]]:2 = quantum.split %[[Q]] : (!quantum.qubit<2>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
// CHECK-NEXT: %[[C:.*]]:2 = quantum.call @outer(%[[S]]#0, %[[S]]#1) : (!quantum.qubit<1>, !quantum.qubit<1>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
// CHECK-NEXT: %[[M:.*]] = quantum.merge %[[C]]#0, %[[C]]#1 : (!quantum.qubit<1>, !quantum.qubit<1>) -> !quantum.qubit<2>
// CHECK-NEXT: quantum.dealloc %[[M]] : !quantum.qubit<2>
// CHECK-NEXT: return
func.func @entry() {
  %q = qillr.alloc : !qillr.qreg<2>
  %a = qillr.subview %q[0] : !qillr.qreg<2> -> !qillr.qreg<1>
  %b = qillr.subview %q[1] : !qillr.qreg<2> -> !qillr.qreg<1>
  qillr.call @outer(%a, %b) : (!qillr.qreg<1>, !qillr.qreg<1>) -> ()
  qillr.dealloc %q : !qillr.qreg<2>
  return
}

// A multi-formal gate can also be proven from disjoint controlled-body targets.
// CHECK-LABEL: func.func @controlled_entry()
// CHECK: quantum.ctrl (%[[C:[^,]+]], %[[A:[^,]+]], %[[B:[^)]+]]) : (!quantum.qubit<1>, !quantum.qubit<1>, !quantum.qubit<1>) -> (!quantum.qubit<1>, !quantum.qubit<1>, !quantum.qubit<1>) {
// CHECK-NEXT: ^bb0(%[[X:[^:]+]]: !quantum.qubit<1>, %[[Y:[^:]+]]: !quantum.qubit<1>):
// CHECK-NEXT: %[[CALL:.*]]:2 = quantum.call @controlled_pair(%[[X]], %[[Y]]) : (!quantum.qubit<1>, !quantum.qubit<1>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
// CHECK-NEXT: quantum.yield %[[CALL]]#0, %[[CALL]]#1 : !quantum.qubit<1>, !quantum.qubit<1>
func.func @controlled_entry() {
  %q = qillr.alloc : !qillr.qreg<3>
  %c = qillr.subview %q[0] : !qillr.qreg<3> -> !qillr.qreg<1>
  %a = qillr.subview %q[1] : !qillr.qreg<3> -> !qillr.qreg<1>
  %b = qillr.subview %q[2] : !qillr.qreg<3> -> !qillr.qreg<1>
  qillr.ctrl (%c) targets(%a, %b) : (!qillr.qreg<1>, !qillr.qreg<1>, !qillr.qreg<1>) -> () {
  ^bb0(%x: !qillr.qreg<1>, %y: !qillr.qreg<1>):
    qillr.call @controlled_pair(%x, %y) : (!qillr.qreg<1>, !qillr.qreg<1>) -> ()
  }
  qillr.dealloc %q : !qillr.qreg<3>
  return
}
// CHECK-LABEL: quantum.gate private @controlled_pair(
// CHECK-SAME: %[[A:[^:]+]]: !quantum.qubit<1>, %[[B:[^:]+]]: !quantum.qubit<1>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
// CHECK-NEXT: %[[C:[^,]+]], %[[T:[^ ]+]] = quantum.CNOT %[[A]], %[[B]] : !quantum.qubit<1>
// CHECK-NEXT: quantum.return %[[C]], %[[T]] : !quantum.qubit<1>, !quantum.qubit<1>
qillr.gate private @controlled_pair(%a: !qillr.qreg<1>, %b: !qillr.qreg<1>) {
  qillr.CNOT %a, %b : !qillr.qreg<1>, !qillr.qreg<1>
  qillr.return
}

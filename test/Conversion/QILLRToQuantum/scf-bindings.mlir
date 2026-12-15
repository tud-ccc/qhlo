// RUN: quantum-opt %s --convert-qillr-to-quantum --quantum-verify-linearity | FileCheck %s --implicit-check-not=qillr. --implicit-check-not=unrealized_conversion_cast
// RUN: quantum-opt %s --convert-qillr-to-quantum --convert-qillr-to-quantum --quantum-verify-linearity -o /dev/null

// A gate's borrowed formal is captured by an if. Its controlled body owns a
// separate borrowed target binding, which a nested for captures and carries.
// Each boundary must restore the enclosing environment before its next update.
// CHECK-LABEL: quantum.gate private @nested_bindings(
// CHECK-SAME: %[[COND:[^:]+]]: i1, %[[N:[^:]+]]: index, %[[Q:[^:]+]]: !quantum.qubit<2>) -> !quantum.qubit<2>
// CHECK-NEXT: %[[ZERO:.*]] = arith.constant 0 : index
// CHECK-NEXT: %[[ONE:.*]] = arith.constant 1 : index
// CHECK-NEXT: %[[IF:.*]] = scf.if %[[COND]] -> (!quantum.qubit<2>) {
// CHECK-NEXT: %[[S:.*]]:2 = quantum.split %[[Q]] : (!quantum.qubit<2>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
// CHECK-NEXT: %[[CTRL:.*]]:2 = quantum.ctrl (%[[S]]#0, %[[S]]#1) : (!quantum.qubit<1>, !quantum.qubit<1>) -> (!quantum.qubit<1>, !quantum.qubit<1>) {
// CHECK-NEXT: ^bb0(%[[TARGET:[^:]+]]: !quantum.qubit<1>):
// CHECK-NEXT: %[[LOOP:.*]] = scf.for %[[IV:[^ ]+]] = %[[ZERO]] to %[[N]] step %[[ONE]] iter_args(%[[STATE:[^ ]+]] = %[[TARGET]]) -> (!quantum.qubit<1>) {
// CHECK-NEXT: %[[X:.*]] = quantum.X %[[STATE]] : !quantum.qubit<1>
// CHECK-NEXT: scf.yield %[[X]] : !quantum.qubit<1>
// CHECK-NEXT: }
// CHECK-NEXT: quantum.yield %[[LOOP]] : !quantum.qubit<1>
// CHECK-NEXT: }
// CHECK-NEXT: %[[M:.*]] = quantum.merge %[[CTRL]]#0, %[[CTRL]]#1 : (!quantum.qubit<1>, !quantum.qubit<1>) -> !quantum.qubit<2>
// CHECK-NEXT: scf.yield %[[M]] : !quantum.qubit<2>
// CHECK-NEXT: } else {
// CHECK-NEXT: scf.yield %[[Q]] : !quantum.qubit<2>
// CHECK-NEXT: }
// CHECK-NEXT: %[[T:.*]]:2 = quantum.split %[[IF]] : (!quantum.qubit<2>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
// CHECK-NEXT: %[[H:.*]] = quantum.H %[[T]]#1 : !quantum.qubit<1>
// CHECK-NEXT: %[[END:.*]] = quantum.merge %[[T]]#0, %[[H]] : (!quantum.qubit<1>, !quantum.qubit<1>) -> !quantum.qubit<2>
// CHECK-NEXT: quantum.return %[[END]] : !quantum.qubit<2>
qillr.gate private @nested_bindings(%cond: i1, %n: index, %q: !qillr.qreg<2>) {
  %zero = arith.constant 0 : index
  %one = arith.constant 1 : index
  %c = qillr.subview %q[0] : !qillr.qreg<2> -> !qillr.qreg<1>
  %t = qillr.subview %q[1] : !qillr.qreg<2> -> !qillr.qreg<1>
  scf.if %cond {
    qillr.ctrl (%c) targets(%t) : (!qillr.qreg<1>, !qillr.qreg<1>) -> () {
    ^bb0(%target: !qillr.qreg<1>):
      scf.for %i = %zero to %n step %one {
        qillr.X %target : !qillr.qreg<1>
      }
    }
  }
  qillr.H %t : !qillr.qreg<1>
  qillr.return
}

// CHECK-LABEL: func.func @invoke(
// CHECK-SAME: %[[COND:[^:]+]]: i1, %[[N:[^:]+]]: index)
// CHECK-NEXT: %[[Q:.*]] = quantum.alloc : !quantum.qubit<2>
// CHECK-NEXT: %[[CALL:.*]] = quantum.call @nested_bindings(%[[COND]], %[[N]], %[[Q]]) : (i1, index, !quantum.qubit<2>) -> !quantum.qubit<2>
// CHECK-NEXT: quantum.dealloc %[[CALL]] : !quantum.qubit<2>
func.func @invoke(%cond: i1, %n: index) {
  %q = qillr.alloc : !qillr.qreg<2>
  qillr.call @nested_bindings(%cond, %n, %q) : (i1, index, !qillr.qreg<2>) -> ()
  qillr.dealloc %q : !qillr.qreg<2>
  return
}

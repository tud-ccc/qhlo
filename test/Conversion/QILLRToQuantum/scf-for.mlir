// RUN: quantum-opt %s --convert-qillr-to-quantum --quantum-verify-linearity | FileCheck %s --implicit-check-not=qillr. --implicit-check-not=unrealized_conversion_cast
// RUN: quantum-opt %s --convert-qillr-to-quantum --canonicalize --convert-quantum-to-qillr | FileCheck %s --check-prefix=ROUNDTRIP --implicit-check-not=quantum.

// Carry complete roots through the loop and nested if. A captured concat uses
// the selected tail of A and all of B; an alias predating the loop sees its exit.
// CHECK-LABEL: func.func @nested_for(
// CHECK-SAME: %[[N:[^:]+]]: index, %[[COND:[^:]+]]: i1, %[[SEED:[^:]+]]: i64) -> i64
// CHECK: %[[ZERO:.*]] = arith.constant 0 : index
// CHECK: %[[STEP:.*]] = arith.constant 1 : index
// CHECK: %[[ONE:.*]] = arith.constant 1 : i64
// CHECK: %[[A:.*]] = quantum.alloc : !quantum.qubit<3>
// CHECK-NEXT: %[[B:.*]] = quantum.alloc : !quantum.qubit<1>
// CHECK-NEXT: %[[LOOP:.*]]:3 = scf.for %[[IV:[^ ]+]] = %[[ZERO]] to %[[N]] step %[[STEP]] iter_args(%[[COUNT:[^ ]+]] = %[[SEED]], %[[IN_A:[^ ]+]] = %[[A]], %[[IN_B:[^ ]+]] = %[[B]]) -> (i64, !quantum.qubit<3>, !quantum.qubit<1>) {
// CHECK-NEXT: %[[IF:.*]]:3 = scf.if %[[COND]] -> (i64, !quantum.qubit<3>, !quantum.qubit<1>) {
// CHECK: %[[S:.*]]:2 = quantum.split %[[IN_A]] : (!quantum.qubit<3>) -> (!quantum.qubit<2>, !quantum.qubit<1>)
// CHECK-NEXT: %[[PAIR:.*]] = quantum.merge %[[S]]#1, %[[IN_B]] : (!quantum.qubit<1>, !quantum.qubit<1>) -> !quantum.qubit<2>
// CHECK-NEXT: %[[X:.*]] = quantum.X %[[PAIR]] : !quantum.qubit<2>
// CHECK-NEXT: %[[OUT:.*]]:2 = quantum.split %[[X]] : (!quantum.qubit<2>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
// CHECK-NEXT: %[[WHOLE:.*]] = quantum.merge %[[S]]#0, %[[OUT]]#0 : (!quantum.qubit<2>, !quantum.qubit<1>) -> !quantum.qubit<3>
// CHECK-NEXT: scf.yield %[[COUNT]], %[[WHOLE]], %[[OUT]]#1 : i64, !quantum.qubit<3>, !quantum.qubit<1>
// CHECK-NEXT: } else {
// CHECK-NEXT: scf.yield %[[SEED]], %[[IN_A]], %[[IN_B]] : i64, !quantum.qubit<3>, !quantum.qubit<1>
// CHECK: %[[LOCAL:.*]] = quantum.alloc : !quantum.qubit<1>
// CHECK-NEXT: %[[H:.*]] = quantum.H %[[LOCAL]] : !quantum.qubit<1>
// CHECK-NEXT: quantum.dealloc %[[H]] : !quantum.qubit<1>
// CHECK: %[[NEXT:.*]] = arith.addi %[[IF]]#0, %[[ONE]] : i64
// CHECK-NEXT: scf.yield %[[NEXT]], %[[IF]]#1, %[[IF]]#2 : i64, !quantum.qubit<3>, !quantum.qubit<1>
// CHECK-NEXT: }
// CHECK-NEXT: %[[TAIL:.*]]:2 = quantum.split %[[LOOP]]#1 : (!quantum.qubit<3>) -> (!quantum.qubit<2>, !quantum.qubit<1>)
// CHECK-NEXT: %[[H:.*]] = quantum.H %[[TAIL]]#1 : !quantum.qubit<1>
// CHECK-NEXT: %[[END:.*]] = quantum.merge %[[TAIL]]#0, %[[H]] : (!quantum.qubit<2>, !quantum.qubit<1>) -> !quantum.qubit<3>
// CHECK-NEXT: quantum.dealloc %[[END]] : !quantum.qubit<3>
// CHECK-NEXT: quantum.dealloc %[[LOOP]]#2 : !quantum.qubit<1>
// CHECK-NEXT: return %[[LOOP]]#0 : i64
// ROUNDTRIP-LABEL: func.func @nested_for(
// ROUNDTRIP: %[[TAIL:.*]] = qillr.subview %{{.*}}[2] : !qillr.qreg<3> -> !qillr.qreg<1>
// ROUNDTRIP-NEXT: %[[PAIR:.*]] = qillr.concat %[[TAIL]], %{{.*}} : (!qillr.qreg<1>, !qillr.qreg<1>) -> !qillr.qreg<2>
// ROUNDTRIP-NEXT: qillr.X %[[PAIR]] : !qillr.qreg<2>
func.func @nested_for(%n: index, %choose: i1, %seed: i64) -> i64 {
  %zero = arith.constant 0 : index
  %step = arith.constant 1 : index
  %one = arith.constant 1 : i64
  %a = qillr.alloc : !qillr.qreg<3>
  %b = qillr.alloc : !qillr.qreg<1>
  %tail = qillr.subview %a[2] : !qillr.qreg<3> -> !qillr.qreg<1>
  %pair = qillr.concat %tail, %b : (!qillr.qreg<1>, !qillr.qreg<1>) -> !qillr.qreg<2>
  %result = scf.for %i = %zero to %n step %step iter_args(%count = %seed) -> i64 {
    %value = scf.if %choose -> i64 {
      qillr.X %pair : !qillr.qreg<2>
      scf.yield %count : i64
    } else {
      scf.yield %seed : i64
    }
    %local = qillr.alloc : !qillr.qreg<1>
    qillr.H %local : !qillr.qreg<1>
    qillr.dealloc %local : !qillr.qreg<1>
    %next = arith.addi %value, %one : i64
    scf.yield %next : i64
  }
  qillr.H %tail : !qillr.qreg<1>
  qillr.dealloc %a : !qillr.qreg<3>
  qillr.dealloc %b : !qillr.qreg<1>
  return %result : i64
}

// A zero-trip loop forwards its incoming root. Local allocations stay in
// the body and have a balanced lifetime on each executed iteration.
// CHECK-LABEL: func.func @zero_for()
// CHECK: %[[ZERO:.*]] = arith.constant 0 : index
// CHECK: %[[STEP:.*]] = arith.constant 1 : index
// CHECK: %[[Q:.*]] = quantum.alloc : !quantum.qubit<1>
// CHECK-NEXT: %[[LOOP:.*]] = scf.for %[[IV:[^ ]+]] = %[[ZERO]] to %[[ZERO]] step %[[STEP]] iter_args(%[[STATE:[^ ]+]] = %[[Q]]) -> (!quantum.qubit<1>) {
// CHECK-NEXT: %[[LOCAL:.*]] = quantum.alloc : !quantum.qubit<1>
// CHECK-NEXT: %[[H:.*]] = quantum.H %[[LOCAL]] : !quantum.qubit<1>
// CHECK-NEXT: quantum.dealloc %[[H]] : !quantum.qubit<1>
// CHECK-NEXT: %[[X:.*]] = quantum.X %[[STATE]] : !quantum.qubit<1>
// CHECK-NEXT: scf.yield %[[X]] : !quantum.qubit<1>
// CHECK-NEXT: }
// CHECK-NEXT: %[[H:.*]] = quantum.H %[[LOOP]] : !quantum.qubit<1>
// CHECK-NEXT: quantum.dealloc %[[H]] : !quantum.qubit<1>
// ROUNDTRIP-LABEL: func.func @zero_for()
// ROUNDTRIP-NEXT: %[[Q:.*]] = qillr.alloc : !qillr.qreg<1>
// ROUNDTRIP-NEXT: qillr.H %[[Q]] : !qillr.qreg<1>
// ROUNDTRIP-NEXT: qillr.dealloc %[[Q]] : !qillr.qreg<1>
func.func @zero_for() {
  %zero = arith.constant 0 : index
  %step = arith.constant 1 : index
  %q = qillr.alloc : !qillr.qreg<1>
  scf.for %i = %zero to %zero step %step {
    %local = qillr.alloc : !qillr.qreg<1>
    qillr.H %local : !qillr.qreg<1>
    qillr.dealloc %local : !qillr.qreg<1>
    qillr.X %q : !qillr.qreg<1>
  }
  qillr.H %q : !qillr.qreg<1>
  qillr.dealloc %q : !qillr.qreg<1>
  return
}

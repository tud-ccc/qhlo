// RUN: quantum-opt %s --convert-qillr-to-quantum --quantum-verify-linearity | FileCheck %s --implicit-check-not=qillr. --implicit-check-not=unrealized_conversion_cast
// RUN: quantum-opt %s --convert-qillr-to-quantum --canonicalize --convert-quantum-to-qillr | FileCheck %s --check-prefix=ROUNDTRIP --implicit-check-not=quantum.

// Before and after have different ordinary signatures. The condition must
// forward the latest whole root to both the loop exit and the after region.
// CHECK-LABEL: func.func @while_outcome(
// CHECK-SAME: %[[N:[^:]+]]: index) -> (index, tensor<1xi1>, tensor<1xi1>)
// CHECK: %[[ZERO:.*]] = arith.constant 0 : index
// CHECK: %[[ONE:.*]] = arith.constant 1 : index
// CHECK: %[[Q:.*]] = quantum.alloc : !quantum.qubit<3>
// CHECK-NEXT: %[[LOOP:.*]]:3 = scf.while (%[[I:[^ ]+]] = %[[ZERO]], %[[STATE:[^ ]+]] = %[[Q]]) : (index, !quantum.qubit<3>) -> (index, !qpu.measurement<1>, !quantum.qubit<3>) {
// CHECK: %[[S:.*]]:3 = quantum.split %[[STATE]] : (!quantum.qubit<3>) -> (!quantum.qubit<1>, !quantum.qubit<1>, !quantum.qubit<1>)
// CHECK-NEXT: %[[H:.*]] = quantum.H %[[S]]#1 : !quantum.qubit<1>
// CHECK-NEXT: %[[WHOLE:.*]] = quantum.merge %[[S]]#0, %[[H]], %[[S]]#2 : (!quantum.qubit<1>, !quantum.qubit<1>, !quantum.qubit<1>) -> !quantum.qubit<3>
// CHECK-NEXT: %[[T:.*]]:3 = quantum.split %[[WHOLE]] : (!quantum.qubit<3>) -> (!quantum.qubit<1>, !quantum.qubit<1>, !quantum.qubit<1>)
// CHECK-NEXT: %[[M:[^,]+]], %[[NEXT:[^ ]+]] = quantum.measure %[[T]]#1 : (!quantum.qubit<1>) -> (!qpu.measurement<1>, !quantum.qubit<1>)
// CHECK-NEXT: %[[MEASURED:.*]] = quantum.merge %[[T]]#0, %[[NEXT]], %[[T]]#2 : (!quantum.qubit<1>, !quantum.qubit<1>, !quantum.qubit<1>) -> !quantum.qubit<3>
// CHECK-NEXT: %[[MORE:.*]] = arith.cmpi slt, %[[I]], %[[N]] : index
// CHECK-NEXT: scf.condition(%[[MORE]]) %[[I]], %[[M]], %[[MEASURED]] : index, !qpu.measurement<1>, !quantum.qubit<3>
// CHECK-NEXT: } do {
// CHECK-NEXT: ^bb0(%[[AFTER_I:[^:]+]]: index, %[[OUTCOME:[^:]+]]: !qpu.measurement<1>, %[[AFTER:[^:]+]]: !quantum.qubit<3>):
// CHECK: %[[S:.*]]:3 = quantum.split %[[AFTER]] : (!quantum.qubit<3>) -> (!quantum.qubit<1>, !quantum.qubit<1>, !quantum.qubit<1>)
// CHECK-NEXT: %[[X:.*]] = quantum.X %[[S]]#1 : !quantum.qubit<1>
// CHECK-NEXT: %[[WHOLE:.*]] = quantum.merge %[[S]]#0, %[[X]], %[[S]]#2 : (!quantum.qubit<1>, !quantum.qubit<1>, !quantum.qubit<1>) -> !quantum.qubit<3>
// CHECK-NEXT: %[[NEXT_I:.*]] = arith.addi %[[AFTER_I]], %[[ONE]] : index
// CHECK-NEXT: scf.yield %[[NEXT_I]], %[[WHOLE]] : index, !quantum.qubit<3>
// CHECK-NEXT: }
// CHECK-NEXT: %[[S:.*]]:3 = quantum.split %[[LOOP]]#2 : (!quantum.qubit<3>) -> (!quantum.qubit<1>, !quantum.qubit<1>, !quantum.qubit<1>)
// CHECK-NEXT: %[[LAST:[^,]+]], %[[END:[^ ]+]] = quantum.measure %[[S]]#1 : (!quantum.qubit<1>) -> (!qpu.measurement<1>, !quantum.qubit<1>)
// CHECK: %[[EARLY:.*]] = qpu.to_bits %[[LOOP]]#1 : !qpu.measurement<1> to tensor<1xi1>
// CHECK-NEXT: %[[LATE:.*]] = qpu.to_bits %[[LAST]] : !qpu.measurement<1> to tensor<1xi1>
// CHECK: return %[[LOOP]]#0, %[[EARLY]], %[[LATE]] : index, tensor<1xi1>, tensor<1xi1>
// ROUNDTRIP-LABEL: func.func @while_outcome(
// ROUNDTRIP: %[[LOOP:.*]]:3 = scf.while (%{{.*}} = %{{.*}}, %{{.*}} = %{{.*}}) : (index, !qillr.qreg<3>) -> (index, !qpu.measurement<1>, !qillr.qreg<3>) {
// ROUNDTRIP: %[[SELECTED:.*]] = qillr.subview %[[LOOP]]#2[1] : !qillr.qreg<3> -> !qillr.qreg<1>
// ROUNDTRIP-NEXT: %[[LAST:.*]] = qillr.measure %[[SELECTED]] : (!qillr.qreg<1>) -> !qpu.measurement<1>
// ROUNDTRIP-NEXT: %{{.*}} = qpu.to_bits %[[LOOP]]#1 : !qpu.measurement<1> to tensor<1xi1>
// ROUNDTRIP-NEXT: %{{.*}} = qpu.to_bits %[[LAST]] : !qpu.measurement<1> to tensor<1xi1>
func.func @while_outcome(%n: index) -> (index, tensor<1xi1>, tensor<1xi1>) {
  %zero = arith.constant 0 : index
  %one = arith.constant 1 : index
  %q = qillr.alloc : !qillr.qreg<3>
  %selected = qillr.subview %q[1] : !qillr.qreg<3> -> !qillr.qreg<1>
  %result:2 = scf.while (%i = %zero) : (index) -> (index, !qpu.measurement<1>) {
    qillr.H %selected : !qillr.qreg<1>
    %m = qillr.measure %selected : (!qillr.qreg<1>) -> !qpu.measurement<1>
    %more = arith.cmpi slt, %i, %n : index
    scf.condition(%more) %i, %m : index, !qpu.measurement<1>
  } do {
  ^bb0(%i: index, %outcome: !qpu.measurement<1>):
    qillr.X %selected : !qillr.qreg<1>
    %next = arith.addi %i, %one : index
    scf.yield %next : index
  }
  %last = qillr.measure %selected : (!qillr.qreg<1>) -> !qpu.measurement<1>
  %early = qpu.to_bits %result#1 : !qpu.measurement<1> to tensor<1xi1>
  %late = qpu.to_bits %last : !qpu.measurement<1> to tensor<1xi1>
  qillr.dealloc %q : !qillr.qreg<3>
  return %result#0, %early, %late : index, tensor<1xi1>, tensor<1xi1>
}

// A false initial condition still executes the before region once.
// CHECK-LABEL: func.func @zero_while()
// CHECK: %[[FALSE:.*]] = arith.constant false
// CHECK: %[[Q:.*]] = quantum.alloc : !quantum.qubit<1>
// CHECK-NEXT: %[[LOOP:.*]] = scf.while (%[[BEFORE:[^ ]+]] = %[[Q]]) : (!quantum.qubit<1>) -> !quantum.qubit<1> {
// CHECK-NEXT: %[[X:.*]] = quantum.X %[[BEFORE]] : !quantum.qubit<1>
// CHECK-NEXT: scf.condition(%[[FALSE]]) %[[X]] : !quantum.qubit<1>
// CHECK-NEXT: } do {
// CHECK-NEXT: ^bb0(%[[AFTER:[^:]+]]: !quantum.qubit<1>):
// CHECK-NEXT: %[[Z:.*]] = quantum.Z %[[AFTER]] : !quantum.qubit<1>
// CHECK-NEXT: scf.yield %[[Z]] : !quantum.qubit<1>
// CHECK-NEXT: }
// CHECK-NEXT: %[[H:.*]] = quantum.H %[[LOOP]] : !quantum.qubit<1>
// CHECK-NEXT: quantum.dealloc %[[H]] : !quantum.qubit<1>
// ROUNDTRIP-LABEL: func.func @zero_while()
// ROUNDTRIP-NEXT: %[[Q:.*]] = qillr.alloc : !qillr.qreg<1>
// ROUNDTRIP-NEXT: qillr.X %[[Q]] : !qillr.qreg<1>
// ROUNDTRIP-NEXT: qillr.H %[[Q]] : !qillr.qreg<1>
// ROUNDTRIP-NEXT: qillr.dealloc %[[Q]] : !qillr.qreg<1>
func.func @zero_while() {
  %false = arith.constant false
  %q = qillr.alloc : !qillr.qreg<1>
  scf.while : () -> () {
    qillr.X %q : !qillr.qreg<1>
    scf.condition(%false)
  } do {
    qillr.Z %q : !qillr.qreg<1>
    scf.yield
  }
  qillr.H %q : !qillr.qreg<1>
  qillr.dealloc %q : !qillr.qreg<1>
  return
}

// RUN: quantum-opt %s --convert-qillr-to-quantum --quantum-verify-linearity | FileCheck %s --implicit-check-not=qillr. --implicit-check-not=unrealized_conversion_cast
// RUN: quantum-opt %s --convert-qillr-to-quantum --canonicalize --convert-quantum-to-qillr | FileCheck %s --check-prefix=ROUNDTRIP --implicit-check-not=quantum.

// Separate branch environments, an unchanged branch, and preexisting aliases.
// CHECK-LABEL: func.func @branch_alias(
// CHECK-SAME: %[[COND:[^:]+]]: i1, %[[SEED:[^:]+]]: i64) -> i64
// CHECK-NEXT: %[[Q:.*]] = quantum.alloc : !quantum.qubit<3>
// CHECK-NEXT: %[[IF:.*]]:2 = scf.if %[[COND]] -> (i64, !quantum.qubit<3>) {
// CHECK-NEXT: %[[S:.*]]:2 = quantum.split %[[Q]] : (!quantum.qubit<3>) -> (!quantum.qubit<1>, !quantum.qubit<2>)
// CHECK-NEXT: %[[X:.*]] = quantum.X %[[S]]#0 : !quantum.qubit<1>
// CHECK-NEXT: %[[M:.*]] = quantum.merge %[[X]], %[[S]]#1 : (!quantum.qubit<1>, !quantum.qubit<2>) -> !quantum.qubit<3>
// CHECK-NEXT: scf.yield %[[SEED]], %[[M]] : i64, !quantum.qubit<3>
// CHECK-NEXT: } else {
// CHECK-NEXT: scf.yield %[[SEED]], %[[Q]] : i64, !quantum.qubit<3>
// CHECK-NEXT: }
// CHECK-NEXT: %[[T:.*]]:2 = quantum.split %[[IF]]#1 : (!quantum.qubit<3>) -> (!quantum.qubit<2>, !quantum.qubit<1>)
// CHECK-NEXT: %[[H:.*]] = quantum.H %[[T]]#1 : !quantum.qubit<1>
// CHECK-NEXT: %[[END:.*]] = quantum.merge %[[T]]#0, %[[H]] : (!quantum.qubit<2>, !quantum.qubit<1>) -> !quantum.qubit<3>
// CHECK-NEXT: quantum.dealloc %[[END]] : !quantum.qubit<3>
// CHECK-NEXT: return %[[IF]]#0 : i64
// ROUNDTRIP-LABEL: func.func @branch_alias(
// ROUNDTRIP: %[[Q:.*]] = qillr.alloc : !qillr.qreg<3>
// ROUNDTRIP: %[[A:.*]] = qillr.subview %[[Q]][0] : !qillr.qreg<3> -> !qillr.qreg<1>
// ROUNDTRIP-NEXT: qillr.X %[[A]] : !qillr.qreg<1>
func.func @branch_alias(%cond: i1, %seed: i64) -> i64 {
  %q = qillr.alloc : !qillr.qreg<3>
  %a = qillr.subview %q[0] : !qillr.qreg<3> -> !qillr.qreg<1>
  %b = qillr.subview %q[2] : !qillr.qreg<3> -> !qillr.qreg<1>
  %value = scf.if %cond -> i64 {
    qillr.X %a : !qillr.qreg<1>
    scf.yield %seed : i64
  } else {
    scf.yield %seed : i64
  }
  qillr.H %b : !qillr.qreg<1>
  qillr.dealloc %q : !qillr.qreg<3>
  return %value : i64
}

// Escaping outcomes retain their snapshots after another measurement and a
// conditional classical store; the earlier load remains an ordinary SSA value.
// CHECK-LABEL: func.func @branch_outcome(
// CHECK-SAME: %[[COND:[^:]+]]: i1, %[[FLAGS:[^:]+]]: memref<1xi1>) -> (i1, tensor<1xi1>, tensor<1xi1>)
// CHECK-NEXT: %[[I:.*]] = arith.constant 0 : index
// CHECK-NEXT: %[[SAVED:.*]] = memref.load %[[FLAGS]][%[[I]]] : memref<1xi1>
// CHECK-NEXT: %[[Q:.*]] = quantum.alloc : !quantum.qubit<1>
// CHECK-NEXT: %[[BASE:[^,]+]], %[[Q1:[^ ]+]] = quantum.measure %[[Q]] : (!quantum.qubit<1>) -> (!qpu.measurement<1>, !quantum.qubit<1>)
// CHECK-NEXT: %[[IF:.*]]:2 = scf.if %[[COND]] -> (!qpu.measurement<1>, !quantum.qubit<1>) {
// CHECK-NEXT: %[[X:.*]] = quantum.X %[[Q1]] : !quantum.qubit<1>
// CHECK-NEXT: %[[M:[^,]+]], %[[Q2:[^ ]+]] = quantum.measure %[[X]] : (!quantum.qubit<1>) -> (!qpu.measurement<1>, !quantum.qubit<1>)
// CHECK-NEXT: %[[BITS:.*]] = qpu.to_bits %[[M]] : !qpu.measurement<1> to tensor<1xi1>
// CHECK-NEXT: %[[BIT:.*]] = tensor.extract %[[BITS]][%[[I]]] : tensor<1xi1>
// CHECK-NEXT: memref.store %[[BIT]], %[[FLAGS]][%[[I]]] : memref<1xi1>
// CHECK-NEXT: scf.yield %[[M]], %[[Q2]] : !qpu.measurement<1>, !quantum.qubit<1>
// CHECK-NEXT: } else {
// CHECK-NEXT: scf.yield %[[BASE]], %[[Q1]] : !qpu.measurement<1>, !quantum.qubit<1>
// CHECK-NEXT: }
// CHECK-NEXT: %[[LAST:[^,]+]], %[[Q3:[^ ]+]] = quantum.measure %[[IF]]#1 : (!quantum.qubit<1>) -> (!qpu.measurement<1>, !quantum.qubit<1>)
// CHECK-NEXT: %[[A:.*]] = qpu.to_bits %[[IF]]#0 : !qpu.measurement<1> to tensor<1xi1>
// CHECK-NEXT: %[[B:.*]] = qpu.to_bits %[[LAST]] : !qpu.measurement<1> to tensor<1xi1>
// CHECK-NEXT: quantum.dealloc %[[Q3]] : !quantum.qubit<1>
// CHECK-NEXT: return %[[SAVED]], %[[A]], %[[B]] : i1, tensor<1xi1>, tensor<1xi1>
// ROUNDTRIP-LABEL: func.func @branch_outcome(
// ROUNDTRIP: %[[IF:.*]]:2 = scf.if %{{.*}} -> (!qpu.measurement<1>, !qillr.qreg<1>) {
// ROUNDTRIP: %[[LAST:.*]] = qillr.measure %[[IF]]#1 : (!qillr.qreg<1>) -> !qpu.measurement<1>
// ROUNDTRIP-NEXT: %{{.*}} = qpu.to_bits %[[IF]]#0 : !qpu.measurement<1> to tensor<1xi1>
// ROUNDTRIP-NEXT: %{{.*}} = qpu.to_bits %[[LAST]] : !qpu.measurement<1> to tensor<1xi1>
func.func @branch_outcome(%cond: i1, %flags: memref<1xi1>) -> (i1, tensor<1xi1>, tensor<1xi1>) {
  %i = arith.constant 0 : index
  %saved = memref.load %flags[%i] : memref<1xi1>
  %q = qillr.alloc : !qillr.qreg<1>
  %base = qillr.measure %q : (!qillr.qreg<1>) -> !qpu.measurement<1>
  %result = scf.if %cond -> !qpu.measurement<1> {
    qillr.X %q : !qillr.qreg<1>
    %m = qillr.measure %q : (!qillr.qreg<1>) -> !qpu.measurement<1>
    %bits = qpu.to_bits %m : !qpu.measurement<1> to tensor<1xi1>
    %bit = tensor.extract %bits[%i] : tensor<1xi1>
    memref.store %bit, %flags[%i] : memref<1xi1>
    scf.yield %m : !qpu.measurement<1>
  } else {
    scf.yield %base : !qpu.measurement<1>
  }
  %last = qillr.measure %q : (!qillr.qreg<1>) -> !qpu.measurement<1>
  %a = qpu.to_bits %result : !qpu.measurement<1> to tensor<1xi1>
  %b = qpu.to_bits %last : !qpu.measurement<1> to tensor<1xi1>
  qillr.dealloc %q : !qillr.qreg<1>
  return %saved, %a, %b : i1, tensor<1xi1>, tensor<1xi1>
}

// An implicit else must forward incoming state; preserve the QPU boundary.
// CHECK-LABEL: qpu.module @scf_device
// CHECK: qpu.circuit @implicit_else(
// CHECK-SAME: %[[COND:[^:]+]]: i1)
// CHECK-NEXT: %[[Q:.*]] = quantum.alloc : !quantum.qubit<1>
// CHECK-NEXT: %[[IF:.*]] = scf.if %[[COND]] -> (!quantum.qubit<1>) {
// CHECK-NEXT: %[[X:.*]] = quantum.X %[[Q]] : !quantum.qubit<1>
// CHECK-NEXT: scf.yield %[[X]] : !quantum.qubit<1>
// CHECK-NEXT: } else {
// CHECK-NEXT: scf.yield %[[Q]] : !quantum.qubit<1>
// CHECK-NEXT: }
// CHECK-NEXT: %[[H:.*]] = quantum.H %[[IF]] : !quantum.qubit<1>
// CHECK-NEXT: quantum.dealloc %[[H]] : !quantum.qubit<1>
// CHECK-NEXT: qpu.return
// ROUNDTRIP-LABEL: qpu.module @scf_device
// ROUNDTRIP: qpu.circuit @implicit_else(%{{[^:]+}}: i1)
// ROUNDTRIP: qillr.X %{{.*}} : !qillr.qreg<1>
// ROUNDTRIP: qillr.H %{{.*}} : !qillr.qreg<1>
qpu.module @scf_device {
  qpu.circuit @implicit_else(%cond: i1) {
    %q = qillr.alloc : !qillr.qreg<1>
    scf.if %cond {
      qillr.X %q : !qillr.qreg<1>
    }
    qillr.H %q : !qillr.qreg<1>
    qillr.dealloc %q : !qillr.qreg<1>
    qpu.return
  }
}

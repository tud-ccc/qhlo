// RUN: quantum-opt %s --convert-qillr-to-quantum --quantum-verify-linearity | FileCheck %s --implicit-check-not=qillr. --implicit-check-not=unrealized_conversion_cast
// RUN: quantum-opt %s --convert-qillr-to-quantum --canonicalize --convert-quantum-to-qillr | FileCheck %s --check-prefix=ROUNDTRIP --implicit-check-not=quantum.

// Each alternative starts with the same root; default forwards it unchanged.
// The post-switch operation uses both aliases and preserves the middle qubit.
// CHECK-LABEL: func.func @switch_alias(
// CHECK-SAME: %[[TAG:[^:]+]]: index, %[[SEED:[^:]+]]: i64) -> i64
// CHECK: %[[Q:.*]] = quantum.alloc : !quantum.qubit<3>
// CHECK-NEXT: %[[SWITCH:.*]]:2 = scf.index_switch %[[TAG]] -> i64, !quantum.qubit<3>
// CHECK-NEXT: case 0 {
// CHECK-NEXT: %[[S:.*]]:2 = quantum.split %[[Q]] : (!quantum.qubit<3>) -> (!quantum.qubit<1>, !quantum.qubit<2>)
// CHECK-NEXT: %[[X:.*]] = quantum.X %[[S]]#0 : !quantum.qubit<1>
// CHECK-NEXT: %[[WHOLE:.*]] = quantum.merge %[[X]], %[[S]]#1 : (!quantum.qubit<1>, !quantum.qubit<2>) -> !quantum.qubit<3>
// CHECK-NEXT: scf.yield %[[SEED]], %[[WHOLE]] : i64, !quantum.qubit<3>
// CHECK: case 7 {
// CHECK-NEXT: %[[S:.*]]:2 = quantum.split %[[Q]] : (!quantum.qubit<3>) -> (!quantum.qubit<2>, !quantum.qubit<1>)
// CHECK-NEXT: %[[H:.*]] = quantum.H %[[S]]#1 : !quantum.qubit<1>
// CHECK-NEXT: %[[WHOLE:.*]] = quantum.merge %[[S]]#0, %[[H]] : (!quantum.qubit<2>, !quantum.qubit<1>) -> !quantum.qubit<3>
// CHECK-NEXT: scf.yield %[[SEED]], %[[WHOLE]] : i64, !quantum.qubit<3>
// CHECK: default {
// CHECK-NEXT: scf.yield %[[SEED]], %[[Q]] : i64, !quantum.qubit<3>
// CHECK-NEXT: }
// CHECK-NEXT: %[[S:.*]]:3 = quantum.split %[[SWITCH]]#1 : (!quantum.qubit<3>) -> (!quantum.qubit<1>, !quantum.qubit<1>, !quantum.qubit<1>)
// CHECK-NEXT: %[[C:[^,]+]], %[[T:[^ ]+]] = quantum.CNOT %[[S]]#0, %[[S]]#2 : !quantum.qubit<1>
// CHECK-NEXT: %[[END:.*]] = quantum.merge %[[C]], %[[S]]#1, %[[T]] : (!quantum.qubit<1>, !quantum.qubit<1>, !quantum.qubit<1>) -> !quantum.qubit<3>
// CHECK-NEXT: quantum.dealloc %[[END]] : !quantum.qubit<3>
// CHECK-NEXT: return %[[SWITCH]]#0 : i64
// ROUNDTRIP-LABEL: func.func @switch_alias(
// ROUNDTRIP: %[[SWITCH:.*]] = scf.index_switch %{{.*}} -> !qillr.qreg<3>
// ROUNDTRIP: %[[A:.*]] = qillr.subview %[[SWITCH]][0] : !qillr.qreg<3> -> !qillr.qreg<1>
// ROUNDTRIP-NEXT: %[[B:.*]] = qillr.subview %[[SWITCH]][2] : !qillr.qreg<3> -> !qillr.qreg<1>
// ROUNDTRIP-NEXT: qillr.CNOT %[[A]], %[[B]] : !qillr.qreg<1>, !qillr.qreg<1>
func.func @switch_alias(%tag: index, %seed: i64) -> i64 {
  %q = qillr.alloc : !qillr.qreg<3>
  %a = qillr.subview %q[0] : !qillr.qreg<3> -> !qillr.qreg<1>
  %b = qillr.subview %q[2] : !qillr.qreg<3> -> !qillr.qreg<1>
  %value = scf.index_switch %tag -> i64
  case 0 {
    qillr.X %a : !qillr.qreg<1>
    scf.yield %seed : i64
  }
  case 7 {
    qillr.H %b : !qillr.qreg<1>
    scf.yield %seed : i64
  }
  default {
    scf.yield %seed : i64
  }
  qillr.CNOT %a, %b : !qillr.qreg<1>, !qillr.qreg<1>
  qillr.dealloc %q : !qillr.qreg<3>
  return %value : i64
}

// Local qubits are released in each branch. Only immutable outcomes escape.
// CHECK-LABEL: func.func @branch_local(
// CHECK-SAME: %[[TAG:[^:]+]]: index) -> !qpu.measurement<1>
// CHECK-NEXT: %[[SWITCH:.*]] = scf.index_switch %[[TAG]] -> !qpu.measurement<1>
// CHECK-NEXT: case 0 {
// CHECK-NEXT: %[[Q:.*]] = quantum.alloc : !quantum.qubit<2>
// CHECK: %[[M:[^,]+]], %[[NEXT:[^ ]+]] = quantum.measure %{{.*}} : (!quantum.qubit<1>) -> (!qpu.measurement<1>, !quantum.qubit<1>)
// CHECK: quantum.dealloc %{{.*}} : !quantum.qubit<2>
// CHECK-NEXT: scf.yield %[[M]] : !qpu.measurement<1>
// CHECK: default {
// CHECK-NEXT: %[[Q:.*]] = quantum.alloc : !quantum.qubit<1>
// CHECK-NEXT: %[[M:[^,]+]], %[[NEXT:[^ ]+]] = quantum.measure %[[Q]] : (!quantum.qubit<1>) -> (!qpu.measurement<1>, !quantum.qubit<1>)
// CHECK-NEXT: quantum.dealloc %[[NEXT]] : !quantum.qubit<1>
// CHECK-NEXT: scf.yield %[[M]] : !qpu.measurement<1>
// CHECK: return %[[SWITCH]] : !qpu.measurement<1>
// ROUNDTRIP-LABEL: func.func @branch_local(
// ROUNDTRIP: qillr.dealloc %{{.*}} : !qillr.qreg<2>
// ROUNDTRIP-NEXT: scf.yield %{{.*}} : !qpu.measurement<1>
// ROUNDTRIP: qillr.dealloc %{{.*}} : !qillr.qreg<1>
// ROUNDTRIP-NEXT: scf.yield %{{.*}} : !qpu.measurement<1>
func.func @branch_local(%tag: index) -> !qpu.measurement<1> {
  %outcome = scf.index_switch %tag -> !qpu.measurement<1>
  case 0 {
    %q = qillr.alloc : !qillr.qreg<2>
    %tail = qillr.subview %q[1] : !qillr.qreg<2> -> !qillr.qreg<1>
    qillr.X %tail : !qillr.qreg<1>
    %m = qillr.measure %tail : (!qillr.qreg<1>) -> !qpu.measurement<1>
    qillr.dealloc %q : !qillr.qreg<2>
    scf.yield %m : !qpu.measurement<1>
  }
  default {
    %q = qillr.alloc : !qillr.qreg<1>
    %m = qillr.measure %q : (!qillr.qreg<1>) -> !qpu.measurement<1>
    qillr.dealloc %q : !qillr.qreg<1>
    scf.yield %m : !qpu.measurement<1>
  }
  return %outcome : !qpu.measurement<1>
}

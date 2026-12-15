// RUN: quantum-opt %s --convert-qillr-to-quantum --quantum-verify-linearity | FileCheck %s --check-prefix=LIFT --implicit-check-not=qillr. --implicit-check-not=unrealized_conversion_cast
// RUN: quantum-opt %s --convert-qillr-to-quantum --convert-quantum-to-qillr | FileCheck %s --check-prefix=ROUNDTRIP --implicit-check-not=quantum. --implicit-check-not=unrealized_conversion_cast
// RUN: quantum-opt %s --convert-qillr-to-quantum --convert-quantum-to-qillr --convert-qillr-to-quantum --quantum-verify-linearity -o /dev/null

// Every measurement emits one immutable outcome. A later measurement cannot
// change an earlier outcome, even when its bits are materialized afterwards.
// LIFT-LABEL: func.func @snapshots()
// LIFT-NEXT: %[[Q:.*]] = quantum.alloc : !quantum.qubit<1>
// LIFT-NEXT: %[[OLD:.*]], %[[Q1:.*]] = quantum.measure %[[Q]] {tag = "first"} : (!quantum.qubit<1>) -> (!qpu.measurement<1>, !quantum.qubit<1>)
// LIFT-NEXT: %[[X:.*]] = quantum.X %[[Q1]] : !quantum.qubit<1>
// LIFT-NEXT: %[[NEW:.*]], %[[Q2:.*]] = quantum.measure %[[X]] : (!quantum.qubit<1>) -> (!qpu.measurement<1>, !quantum.qubit<1>)
// LIFT-NEXT: %[[A:.*]] = qpu.to_bits %[[OLD]] : !qpu.measurement<1> to tensor<1xi1>
// LIFT-NEXT: %[[B:.*]] = qpu.to_bits %[[NEW]] : !qpu.measurement<1> to tensor<1xi1>
// LIFT-NEXT: quantum.dealloc %[[Q2]] : !quantum.qubit<1>
// LIFT-NEXT: return %[[A]], %[[B]] : tensor<1xi1>, tensor<1xi1>
// ROUNDTRIP-LABEL: func.func @snapshots()
// ROUNDTRIP-NEXT: %[[Q:.*]] = qillr.alloc : !qillr.qreg<1>
// ROUNDTRIP-NEXT: %[[OLD:.*]] = qillr.measure %[[Q]] {tag = "first"} : (!qillr.qreg<1>) -> !qpu.measurement<1>
// ROUNDTRIP-NEXT: qillr.X %[[Q]] : !qillr.qreg<1>
// ROUNDTRIP-NEXT: %[[NEW:.*]] = qillr.measure %[[Q]] : (!qillr.qreg<1>) -> !qpu.measurement<1>
// ROUNDTRIP-NEXT: %[[A:.*]] = qpu.to_bits %[[OLD]] : !qpu.measurement<1> to tensor<1xi1>
// ROUNDTRIP-NEXT: %[[B:.*]] = qpu.to_bits %[[NEW]] : !qpu.measurement<1> to tensor<1xi1>
// ROUNDTRIP-NEXT: qillr.dealloc %[[Q]] : !qillr.qreg<1>
// ROUNDTRIP-NEXT: return %[[A]], %[[B]] : tensor<1xi1>, tensor<1xi1>
func.func @snapshots() -> (tensor<1xi1>, tensor<1xi1>) {
  %q = qillr.alloc : !qillr.qreg<1>
  %old = qillr.measure %q {tag = "first"} : (!qillr.qreg<1>) -> !qpu.measurement<1>
  qillr.X %q : !qillr.qreg<1>
  %new = qillr.measure %q : (!qillr.qreg<1>) -> !qpu.measurement<1>
  %a = qpu.to_bits %old : !qpu.measurement<1> to tensor<1xi1>
  %b = qpu.to_bits %new : !qpu.measurement<1> to tensor<1xi1>
  qillr.dealloc %q : !qillr.qreg<1>
  return %a, %b : tensor<1xi1>, tensor<1xi1>
}

// A reversed, multi-root input is measured once, in logical reference order.
// LIFT-LABEL: func.func @selected()
// LIFT: quantum.merge %{{.*}}, %{{.*}} : (!quantum.qubit<1>, !quantum.qubit<1>) -> !quantum.qubit<2>
// LIFT: %[[M:.*]], %{{.*}} = quantum.measure %{{.*}} : (!quantum.qubit<2>) -> (!qpu.measurement<2>, !quantum.qubit<2>)
// LIFT-NOT: quantum.measure
// LIFT: %[[BITS:.*]] = qpu.to_bits %[[M]] : !qpu.measurement<2> to memref<2xi1>
// LIFT: return %[[BITS]] : memref<2xi1>
// ROUNDTRIP-LABEL: func.func @selected()
// ROUNDTRIP: %[[REF:.*]] = qillr.concat %{{.*}}, %{{.*}} : (!qillr.qreg<1>, !qillr.qreg<1>) -> !qillr.qreg<2>
// ROUNDTRIP: %[[M:.*]] = qillr.measure %[[REF]] : (!qillr.qreg<2>) -> !qpu.measurement<2>
// ROUNDTRIP-NOT: qillr.measure
// ROUNDTRIP: %[[BITS:.*]] = qpu.to_bits %[[M]] : !qpu.measurement<2> to memref<2xi1>
// ROUNDTRIP: return %[[BITS]] : memref<2xi1>
func.func @selected() -> memref<2xi1> {
  %a = qillr.alloc : !qillr.qreg<3>
  %b = qillr.alloc : !qillr.qreg<2>
  %a2 = qillr.subview %a[2] : !qillr.qreg<3> -> !qillr.qreg<1>
  %b0 = qillr.subview %b[0] : !qillr.qreg<2> -> !qillr.qreg<1>
  %ref = qillr.concat %b0, %a2 : (!qillr.qreg<1>, !qillr.qreg<1>) -> !qillr.qreg<2>
  %m = qillr.measure %ref : (!qillr.qreg<2>) -> !qpu.measurement<2>
  %bits = qpu.to_bits %m : !qpu.measurement<2> to memref<2xi1>
  qillr.dealloc %a : !qillr.qreg<3>
  qillr.dealloc %b : !qillr.qreg<2>
  return %bits : memref<2xi1>
}

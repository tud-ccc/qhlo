// RUN: quantum-opt %s --cse | FileCheck %s

// Identical tensor reads can be shared across later measurements. Distinct
// measurements are effects and must remain distinct, even on the same input.
// CHECK-LABEL: func.func @snapshots(
func.func @snapshots(%q: !qillr.qreg<1>) -> (tensor<1xi1>, tensor<1xi1>, tensor<1xi1>) {
  // CHECK: %[[FIRST:.*]] = qillr.measure %{{.*}} : (!qillr.qreg<1>) -> !qpu.measurement<1>
  %first = qillr.measure %q : (!qillr.qreg<1>) -> !qpu.measurement<1>
  // CHECK: %[[A:.*]] = qpu.to_bits %[[FIRST]] : !qpu.measurement<1> to tensor<1xi1>
  %a = qpu.to_bits %first : !qpu.measurement<1> to tensor<1xi1>
  // CHECK: %[[SECOND:.*]] = qillr.measure %{{.*}} : (!qillr.qreg<1>) -> !qpu.measurement<1>
  %second = qillr.measure %q : (!qillr.qreg<1>) -> !qpu.measurement<1>
  %again = qpu.to_bits %first : !qpu.measurement<1> to tensor<1xi1>
  // CHECK-NOT: qpu.to_bits %[[FIRST]]
  // CHECK: %[[B:.*]] = qpu.to_bits %[[SECOND]] : !qpu.measurement<1> to tensor<1xi1>
  %b = qpu.to_bits %second : !qpu.measurement<1> to tensor<1xi1>
  // CHECK-NEXT: return %[[A]], %[[A]], %[[B]] : tensor<1xi1>, tensor<1xi1>, tensor<1xi1>
  return %a, %again, %b : tensor<1xi1>, tensor<1xi1>, tensor<1xi1>
}

// RUN: quantum-opt %s -cse | FileCheck %s

// Immutable measurement values can be read repeatedly without memory effects.
// CHECK-LABEL: @snapshot
func.func @snapshot(%m: !qpu.measurement<2>) -> (tensor<2xi1>, tensor<2xi1>) {
  // CHECK: %[[BITS:.*]] = qpu.to_bits
  // CHECK-NOT: qpu.to_bits
  // CHECK: return %[[BITS]], %[[BITS]]
  %a = "qpu.to_bits"(%m) : (!qpu.measurement<2>) -> tensor<2xi1>
  %b = "qpu.to_bits"(%m) : (!qpu.measurement<2>) -> tensor<2xi1>
  return %a, %b : tensor<2xi1>, tensor<2xi1>
}

// Buffer materialization creates distinct allocations, even for the same source.
// CHECK-LABEL: @buffers
func.func @buffers(%m: !qpu.measurement<2>) -> (memref<2xi1>, memref<2xi1>) {
  // CHECK: %[[A:.*]] = qpu.to_bits
  // CHECK: %[[B:.*]] = qpu.to_bits
  // CHECK: return %[[A]], %[[B]]
  %a = "qpu.to_bits"(%m) : (!qpu.measurement<2>) -> memref<2xi1>
  %b = "qpu.to_bits"(%m) : (!qpu.measurement<2>) -> memref<2xi1>
  return %a, %b : memref<2xi1>, memref<2xi1>
}

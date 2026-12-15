// RUN: quantum-opt %s | quantum-opt | FileCheck %s
// RUN: quantum-opt %s --mlir-print-op-generic | quantum-opt | FileCheck %s

// CHECK-LABEL: qpu.module @assembly
qpu.module @assembly [#qpu.target<qubits = 2, coupling = [[0, 1]]>] {
  // CHECK: qpu.circuit @empty() attributes {test.marker} {
  // CHECK-NEXT: qpu.return
  qpu.circuit @empty() attributes {test.marker} {
    qpu.return
  }

  // CHECK: qpu.circuit @snapshot(%[[ANGLE:.*]]: f64 {test.arg}) -> (tensor<2xi1> {test.result}, memref<2xi1>) {
  qpu.circuit @snapshot(%angle: f64 {test.arg}) -> (tensor<2xi1> {test.result}, memref<2xi1>) {
    %q = quantum.alloc : !quantum.qubit<2>
    %rotated = quantum.Rz(%angle) %q : !quantum.qubit<2>
    %m, %next = quantum.measure %rotated : (!quantum.qubit<2>) -> (!qpu.measurement<2>, !quantum.qubit<2>)
    // CHECK: %[[TENSOR:.*]] = qpu.to_bits %[[M:.*]] {test.read} : !qpu.measurement<2> to tensor<2xi1>
    %tensor = qpu.to_bits %m {test.read} : !qpu.measurement<2> to tensor<2xi1>
    // CHECK-NEXT: %[[BUFFER:.*]] = qpu.to_bits %[[M]] : !qpu.measurement<2> to memref<2xi1>
    %buffer = qpu.to_bits %m : !qpu.measurement<2> to memref<2xi1>
    quantum.dealloc %next : !quantum.qubit<2>
    // CHECK: qpu.return %[[TENSOR]], %[[BUFFER]] : tensor<2xi1>, memref<2xi1>
    qpu.return %tensor, %buffer : tensor<2xi1>, memref<2xi1>
  }

  // CHECK: qpu.circuit @buffer(%[[BITS:.*]]: memref<2xi1>) -> memref<2xi1> {
  // CHECK-NEXT: qpu.return %[[BITS]] : memref<2xi1>
  qpu.circuit @buffer(%bits: memref<2xi1>) -> memref<2xi1> {
    qpu.return %bits : memref<2xi1>
  }
}

// CHECK-LABEL: func.func @compare(
// CHECK-SAME: %[[REG:.*]]: !qpu.measurement<2>, %[[CMP:.*]]: i2
func.func @compare(%reg: !qpu.measurement<2>, %cmp: i2) -> (i1, i1) {
  // CHECK: %[[TENSOR:.*]] = qpu.to_bits %[[REG]] : !qpu.measurement<2> to tensor<2xi1>
  %tensor = qpu.to_bits %reg : !qpu.measurement<2> to tensor<2xi1>
  // CHECK-NEXT: %[[BUFFER:.*]] = qpu.to_bits %[[REG]] : !qpu.measurement<2> to memref<2xi1>
  %buffer = qpu.to_bits %reg : !qpu.measurement<2> to memref<2xi1>
  // CHECK-NEXT: %[[A:.*]] = qpu.bits_eq %[[TENSOR]], %[[CMP]] {test.compare} : tensor<2xi1>, i2
  %a = qpu.bits_eq %tensor, %cmp {test.compare} : tensor<2xi1>, i2
  // CHECK-NEXT: %[[B:.*]] = qpu.bits_eq %[[BUFFER]], %[[CMP]] : memref<2xi1>, i2
  %b = qpu.bits_eq %buffer, %cmp : memref<2xi1>, i2
  // CHECK-NEXT: return %[[A]], %[[B]] : i1, i1
  return %a, %b : i1, i1
}

// CHECK-LABEL: func.func @execute_buffers(
// CHECK-SAME: %[[BUFFER:.*]]: memref<2xi1>
func.func @execute_buffers(%buffer: memref<2xi1>) -> memref<2xi1> {
  // CHECK: %[[RESULT:.*]] = qpu.execute @assembly::@buffer ins (%[[BUFFER]] : memref<2xi1>) outs (%[[BUFFER]] : memref<2xi1>)
  %result = qpu.execute @assembly::@buffer ins(%buffer : memref<2xi1>) outs(%buffer : memref<2xi1>)
  // CHECK-NEXT: return %[[RESULT]] : memref<2xi1>
  return %result : memref<2xi1>
}

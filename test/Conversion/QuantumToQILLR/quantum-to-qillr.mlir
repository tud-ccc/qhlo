// RUN: quantum-opt %s --convert-quantum-to-qillr -split-input-file | FileCheck %s

// CHECK-LABEL: func.func @return_single_qubit(
// CHECK: ) -> tensor<1xi1> {
func.func @return_single_qubit() -> tensor<1xi1> {
    // CHECK-DAG: %[[Q:.+]] = qillr.alloc : !qillr.qreg<1>
    %q = "quantum.alloc" () : () -> (!quantum.qubit<1>)
    %c = "arith.constant"() <{value = dense<false> : tensor<1xi1>}> : () -> tensor<1xi1>
    // CHECK-DAG: %[[R:.*]] = qillr.measure %[[Q]] : (!qillr.qreg<1>) -> !qpu.measurement<1>
    // CHECK-DAG: %[[MT:.+]] = qpu.to_bits %[[R]] : !qpu.measurement<1> to tensor<1xi1>
    %m, %q_m = "quantum.measure" (%q) : (!quantum.qubit<1>) -> (!qpu.measurement<1>, !quantum.qubit<1>)
    %mt = "qpu.to_bits"(%m) : (!qpu.measurement<1>) -> (tensor<1xi1>)
    %cnew = "tensor.insert_slice"(%mt, %c) <{operandSegmentSizes = array<i32: 1, 1, 0, 0, 0>, static_offsets = array<i64: 0>, static_sizes = array<i64: 1>, static_strides = array<i64: 1>}> : (tensor<1xi1>, tensor<1xi1>) -> tensor<1xi1>
    // CHECK: %[[UPDATED:.*]] = tensor.insert_slice %[[MT]] into %{{.*}}[0] [1] [1] : tensor<1xi1> into tensor<1xi1>
    // CHECK-DAG: qillr.dealloc %[[Q]] : !qillr.qreg<1>
    "quantum.dealloc" (%q_m) : (!quantum.qubit<1>) -> ()
    // CHECK: return %[[UPDATED]]
    func.return %cnew : tensor<1xi1>
}

// -----

// CHECK-LABEL: func.func @return_single_measurement_result(
// CHECK: ) -> tensor<1xi1> {
func.func @return_single_measurement_result() -> (tensor<1xi1>) {
    // CHECK-DAG: %[[Q:.+]] = qillr.alloc : !qillr.qreg<1>
    %q = "quantum.alloc" () : () -> (!quantum.qubit<1>)
    %c = "arith.constant"() <{value = dense<false> : tensor<1xi1>}> : () -> tensor<1xi1>
    // CHECK-DAG: %[[R:.*]] = qillr.measure %[[Q]] : (!qillr.qreg<1>) -> !qpu.measurement<1>
    // CHECK-DAG: %[[MT:.+]] = qpu.to_bits %[[R]] : !qpu.measurement<1> to tensor<1xi1>
    %m, %q_m = "quantum.measure" (%q) : (!quantum.qubit<1>) -> (!qpu.measurement<1>, !quantum.qubit<1>)
    %mt = "qpu.to_bits"(%m) : (!qpu.measurement<1>) -> (tensor<1xi1>)
    %cnew = "tensor.insert_slice"(%mt, %c) <{operandSegmentSizes = array<i32: 1, 1, 0, 0, 0>, static_offsets = array<i64: 0>, static_sizes = array<i64: 1>, static_strides = array<i64: 1>}> : (tensor<1xi1>, tensor<1xi1>) -> tensor<1xi1>
    // CHECK: %[[UPDATED:.*]] = tensor.insert_slice %[[MT]] into %{{.*}}[0] [1] [1] : tensor<1xi1> into tensor<1xi1>
    // CHECK-DAG: qillr.dealloc %[[Q]] : !qillr.qreg<1>
    "quantum.dealloc" (%q_m) : (!quantum.qubit<1>) -> ()
    // CHECK: return %[[UPDATED]]
    func.return %cnew : tensor<1xi1>
}

// -----

// CHECK-LABEL: func.func @convertHOp(
func.func @convertHOp() -> () {
    // CHECK-NEXT: %[[Q:.+]] = qillr.alloc : !qillr.qreg<1>
    %q = "quantum.alloc" () : () -> (!quantum.qubit<1>)
    // CHECK-NEXT: qillr.H %[[Q]] : !qillr.qreg<1>
    %q1 = "quantum.H" (%q) : (!quantum.qubit<1>) -> (!quantum.qubit<1>)
    // CHECK-DAG: qillr.dealloc %[[Q]] : !qillr.qreg<1>
    "quantum.dealloc" (%q1) : (!quantum.qubit<1>) -> ()
    // CHECK-NEXT: return
    return
}

// -----

// CHECK-LABEL: func.func @convertSwap(
func.func @convertSwap() -> () {
    // CHECK-NEXT: %[[Q1:.+]] = qillr.alloc : !qillr.qreg<1>
    // CHECK-NEXT: %[[Q2:.+]] = qillr.alloc : !qillr.qreg<1>
    %q1 = "quantum.alloc"() : () -> (!quantum.qubit<1>)
    %q2 = "quantum.alloc"() : () -> (!quantum.qubit<1>)
    // CHECK-NEXT: qillr.swap %[[Q1]], %[[Q2]] : !qillr.qreg<1>, !qillr.qreg<1>
    %q1_out, %q2_out = "quantum.SWAP"(%q1, %q2) : (!quantum.qubit<1>, !quantum.qubit<1>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
    return
}

// -----

// CHECK-LABEL: func.func @convertFunc(
func.func @convertFunc() -> () {
    // CHECK-NEXT: %[[Q:.+]] = qillr.alloc : !qillr.qreg<1>
    %q = "quantum.alloc"() : () -> (!quantum.qubit<1>)
    // CHECK-DAG: qillr.dealloc %[[Q]] : !qillr.qreg<1>
    "quantum.dealloc"(%q) : (!quantum.qubit<1>) -> ()
    return
}

// -----

// CHECK-LABEL: func.func @convert_split(
func.func @convert_split() -> () {
    // CHECK-DAG: %[[Q:.+]] = qillr.alloc : !qillr.qreg<2>
    %q = "quantum.alloc"() : () -> (!quantum.qubit<2>)
    // CHECK-NOT: quantum.split
    %q1, %q2 = "quantum.split"(%q) : (!quantum.qubit<2>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
    %whole = quantum.merge %q1, %q2 : (!quantum.qubit<1>, !quantum.qubit<1>) -> !quantum.qubit<2>
    // CHECK: qillr.dealloc %[[Q]] : !qillr.qreg<2>
    quantum.dealloc %whole : !quantum.qubit<2>
    return
}

// -----

// CHECK-LABEL: func.func @convert_split_merge(
func.func @convert_split_merge() -> () {
    // CHECK-DAG: %[[Q:.+]] = qillr.alloc : !qillr.qreg<2>
    %q = "quantum.alloc"() : () -> (!quantum.qubit<2>)
    // CHECK-NOT: quantum.split
    %q1, %q2 = "quantum.split"(%q) : (!quantum.qubit<2>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
    // CHECK-NOT: quantum.merge
    %q3 = "quantum.merge" (%q1, %q2) : (!quantum.qubit<1>, !quantum.qubit<1>) -> (!quantum.qubit<2>)
    // CHECK-DAG: qillr.dealloc %[[Q]] : !qillr.qreg<2>
    "quantum.dealloc"(%q3) : (!quantum.qubit<2>) -> ()
    return
}

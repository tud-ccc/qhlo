// RUN: quantum-opt %s --convert-quantum-to-qillr | FileCheck %s

func.func @strided_results() -> tensor<8xi1> {
  // CHECK-LABEL: @strided_results
  %q = "quantum.alloc"() : () -> !quantum.qubit<3>
  %initial = arith.constant dense<false> : tensor<8xi1>
  %m, %next = "quantum.measure"(%q) : (!quantum.qubit<3>) -> (!qpu.measurement<3>, !quantum.qubit<3>)
  %bits = "qpu.to_bits"(%m) : (!qpu.measurement<3>) -> tensor<3xi1>
  // CHECK: %[[STORAGE:.*]] = qillr.measure %{{.*}} : (!qillr.qreg<3>) -> !qpu.measurement<3>
  // CHECK: %[[BITS:.*]] = qpu.to_bits %[[STORAGE]] : !qpu.measurement<3> to tensor<3xi1>
  // CHECK: tensor.insert_slice %[[BITS]] into %{{.*}}[1] [3] [2] : tensor<3xi1> into tensor<8xi1>
  %result = tensor.insert_slice %bits into %initial[1] [3] [2]
    : tensor<3xi1> into tensor<8xi1>
  "quantum.dealloc"(%next) : (!quantum.qubit<3>) -> ()
  return %result : tensor<8xi1>
}

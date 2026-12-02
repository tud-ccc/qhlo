// RUN: quantum-opt %s --convert-quantum-to-qillr | FileCheck %s

func.func @strided_results() -> tensor<8xi1> {
  // CHECK-LABEL: @strided_results
  %q = "quantum.alloc"() : () -> !quantum.qubit<3>
  %initial = arith.constant dense<false> : tensor<8xi1>
  %m, %next = "quantum.measure"(%q) : (!quantum.qubit<3>) -> (!quantum.measurement<3>, !quantum.qubit<3>)
  %bits = "qpu.to_bits"(%m) : (!quantum.measurement<3>) -> tensor<3xi1>
  // CHECK: "qillr.measure"(%{{.*}}, %{{.*}}) <{inputIndex = [], operandSegmentSizes = array<i32: 1, 1>, resultAccesses = [#qillr.range<start = 1, stop = 5, stride = 2>], resultIndex = []}>
  %result = tensor.insert_slice %bits into %initial[1] [3] [2]
    : tensor<3xi1> into tensor<8xi1>
  "quantum.deallocate"(%next) : (!quantum.qubit<3>) -> ()
  return %result : tensor<8xi1>
}

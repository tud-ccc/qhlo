// RUN: quantum-opt %s --split-input-file --verify-diagnostics

func.func @non_bit_tensor(%out: tensor<2xi32>) {
  // expected-error @+1 {{'output' must be variadic of rank-one tensor or memref of i1}}
  %result = qpu.execute @device::@circuit ins() outs(%out : tensor<2xi32>)
  return
}

// -----

func.func @wrong_rank_buffer(%out: memref<2x2xi1>) {
  // expected-error @+1 {{'output' must be variadic of rank-one tensor or memref of i1}}
  %result = qpu.execute @device::@circuit ins() outs(%out : memref<2x2xi1>)
  return
}

// -----

func.func @non_bit_result() {
  // expected-error @+1 {{result #0 must be variadic of rank-one tensor or memref of i1}}
  %result = "qpu.execute"() <{circuit = @device::@circuit, operandSegmentSizes = array<i32: 0, 0>}> : () -> tensor<2xi32>
  return
}

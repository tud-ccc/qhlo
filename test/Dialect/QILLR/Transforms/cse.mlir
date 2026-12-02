// RUN: quantum-opt %s -cse -split-input-file | FileCheck %s
// --debug -mlir-print-ir-after-all

// CHECK-LABEL: @single_read_replaced
func.func public @single_read_replaced() -> (tensor<1xi1>, tensor<1xi1>) {
// CHECK: %[[q:.+]] = "qillr.alloc"() : () -> !qillr.qreg<1>
%0 = "qillr.alloc"() : () -> !qillr.qreg<1>
// CHECK: %[[r:.+]] = "qillr.ralloc"() : () -> !qillr.rreg<1>
%1 = "qillr.ralloc"() : () -> !qillr.rreg<1>
// CHECK: "qillr.measure"(%[[q]], %[[r]]) <{inputIndex = [], operandSegmentSizes = array<i32: 1, 1>, resultIndex = []}> : (!qillr.qreg<1>, !qillr.rreg<1>) -> ()
"qillr.measure"(%0, %1) <{inputIndex = [], operandSegmentSizes = array<i32: 1, 1>, resultIndex = []}> : (!qillr.qreg<1>, !qillr.rreg<1>) -> ()
// CHECK: %[[m1:.+]] = "qpu.to_bits"(%[[r]]) : (!qillr.rreg<1>) -> tensor<1xi1>
%3 = "qpu.to_bits"(%1) : (!qillr.rreg<1>) -> tensor<1xi1>
// CHECK-NOT: "qpu.to_bits"(%[[r]]) : (!qillr.rreg<1>) -> tensor<1xi1>
%5 = "qpu.to_bits"(%1) : (!qillr.rreg<1>) -> tensor<1xi1>
// CHECK: "qillr.reset"(%[[q]]) <{index = []}> : (!qillr.qreg<1>) -> ()
"qillr.reset"(%0) <{index = []}> : (!qillr.qreg<1>) -> ()
// CHECK: return %[[m1]], %[[m1]] : tensor<1xi1>, tensor<1xi1>
return %3, %5 : tensor<1xi1>, tensor<1xi1>
}


// -----

// CHECK-LABEL: @multiple_measure_read_replaced
func.func public @multiple_measure_read_replaced() -> (tensor<1xi1>, tensor<1xi1>, tensor<1xi1>) {
// CHECK: %[[q:.+]] = "qillr.alloc"() : () -> !qillr.qreg<1>
%0 = "qillr.alloc"() : () -> !qillr.qreg<1>
// CHECK: %[[r:.+]] = "qillr.ralloc"() : () -> !qillr.rreg<1>
%1 = "qillr.ralloc"() : () -> !qillr.rreg<1>
// CHECK: "qillr.measure"(%[[q]], %[[r]]) <{inputIndex = [], operandSegmentSizes = array<i32: 1, 1>, resultIndex = []}> : (!qillr.qreg<1>, !qillr.rreg<1>) -> ()
"qillr.measure"(%0, %1) <{inputIndex = [], operandSegmentSizes = array<i32: 1, 1>, resultIndex = []}> : (!qillr.qreg<1>, !qillr.rreg<1>) -> ()
// CHECK: %[[m1:.+]] = "qpu.to_bits"(%[[r]]) : (!qillr.rreg<1>) -> tensor<1xi1>
%3 = "qpu.to_bits"(%1) : (!qillr.rreg<1>) -> tensor<1xi1>
// CHECK-NOT: "qpu.to_bits"(%[[r]])
%5 = "qpu.to_bits"(%1) : (!qillr.rreg<1>) -> tensor<1xi1>
// CHECK: "qillr.reset"(%[[q]]) <{index = []}> : (!qillr.qreg<1>) -> ()
"qillr.reset"(%0) <{index = []}> : (!qillr.qreg<1>) -> ()
// CHECK: "qillr.measure"(%[[q]], %[[r]]) <{inputIndex = [], operandSegmentSizes = array<i32: 1, 1>, resultIndex = []}> : (!qillr.qreg<1>, !qillr.rreg<1>) -> ()
"qillr.measure"(%0, %1) <{inputIndex = [], operandSegmentSizes = array<i32: 1, 1>, resultIndex = []}> : (!qillr.qreg<1>, !qillr.rreg<1>) -> ()
// CHECK: %[[m2:.+]] = "qpu.to_bits"(%[[r]]) : (!qillr.rreg<1>) -> tensor<1xi1>
%7 = "qpu.to_bits"(%1) : (!qillr.rreg<1>) -> tensor<1xi1>
// CHECK: return %[[m1]], %[[m1]], %[[m2]]
return %3, %5, %7 : tensor<1xi1>, tensor<1xi1>, tensor<1xi1>
}


// -----

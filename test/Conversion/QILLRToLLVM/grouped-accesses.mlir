// RUN: quantum-opt %s --convert-qillr-to-llvm --canonicalize | FileCheck %s
// CHECK-LABEL: func.func @grouped
// Each allocation occupies its full extent in the QIR handle address space.
// CHECK-DAG: %[[TID:.*]] = llvm.mlir.constant(12 : i64)
// CHECK-DAG: %[[BID:.*]] = llvm.mlir.constant(8 : i64)
// CHECK-DAG: %[[AID:.*]] = llvm.mlir.constant(0 : i64)
// CHECK-DAG: %[[ONE:.*]] = llvm.mlir.constant(1 : i64)
// CHECK-DAG: %[[THREE:.*]] = llvm.mlir.constant(3 : i64)
// CHECK-DAG: %[[FIVE:.*]] = llvm.mlir.constant(5 : i64)
// CHECK: %[[A:.*]] = llvm.inttoptr %[[AID]]
// CHECK: %[[B:.*]] = llvm.inttoptr %[[BID]]
// CHECK: %[[T:.*]] = llvm.inttoptr %[[TID]]
// CHECK: %[[ABASE:.*]] = llvm.ptrtoint %[[A]]
// CHECK: %[[A1ID:.*]] = llvm.add %[[ABASE]], %[[ONE]]
// CHECK: %[[A1:.*]] = llvm.inttoptr %[[A1ID]]
// CHECK: llvm.call @__quantum__qis__cnot__body(%[[A1]], %[[T]])
// CHECK: llvm.add %{{.*}}, %[[THREE]]
// CHECK: llvm.call @__quantum__qis__cnot__body
// CHECK: llvm.add %{{.*}}, %[[FIVE]]
// CHECK: llvm.call @__quantum__qis__cnot__body
// CHECK: llvm.call @__quantum__qis__cnot__body(%[[B]], %{{.*}})
// CHECK: llvm.call @__quantum__qis__cnot__body
// CHECK: llvm.call @__quantum__qis__cnot__body
// CHECK-NOT: llvm.call @__quantum__qis__cnot__body
// CHECK: return
module {
func.func @grouped() {
 %a = "qillr.alloc"() : () -> !qillr.qreg<8>
 %b = "qillr.alloc"() : () -> !qillr.qreg<4>
 %t = "qillr.alloc"() : () -> !qillr.qreg<6>
 "qillr.CNOT"(%a, %b, %t) <{operandSegmentSizes = array<i32: 2, 1>, controlAccesses = [#qillr.range<start = 1, stop = 5, stride = 2>, #qillr.range<start = 0, stop = 2, stride = 1>]}> : (!qillr.qreg<8>, !qillr.qreg<4>, !qillr.qreg<6>) -> ()
 return
}
}

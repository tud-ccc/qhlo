// RUN: quantum-opt %s --convert-qillr-to-quantum --quantum-verify-linearity | FileCheck %s --implicit-check-not=qillr. --implicit-check-not=unrealized_conversion_cast
// RUN: quantum-opt %s --convert-qillr-to-quantum --convert-quantum-to-qillr | FileCheck %s --implicit-check-not=quantum. --implicit-check-not=unrealized_conversion_cast

// Classical variable storage is independent of measurement outcome storage.
// This models bit[4] flags = "1010"; flags[1] = measure q;
// flags[3] = flags[0] ^ flags[1]. QASM bit zero is the rightmost bit.
// CHECK-LABEL: qpu.module @program
// CHECK: qpu.circuit @flags() -> memref<4xi1>
// CHECK: %[[I0:.*]] = arith.constant 0 : index
// CHECK: %[[I1:.*]] = arith.constant 1 : index
// CHECK: %[[I2:.*]] = arith.constant 2 : index
// CHECK: %[[I3:.*]] = arith.constant 3 : index
// CHECK: %[[ZERO:.*]] = arith.constant false
// CHECK: %[[ONE:.*]] = arith.constant true
// CHECK: %[[FLAGS:.*]] = memref.alloc() : memref<4xi1>
// CHECK-NEXT: memref.store %[[ZERO]], %[[FLAGS]][%[[I0]]] : memref<4xi1>
// CHECK-NEXT: memref.store %[[ONE]], %[[FLAGS]][%[[I1]]] : memref<4xi1>
// CHECK-NEXT: memref.store %[[ZERO]], %[[FLAGS]][%[[I2]]] : memref<4xi1>
// CHECK-NEXT: memref.store %[[ONE]], %[[FLAGS]][%[[I3]]] : memref<4xi1>
// CHECK: %[[M:[^, ]+]]{{(, %[^ ]+)?}} = {{(qillr|quantum)}}.measure %{{.*}} : {{.*}}!qpu.measurement<1>
// CHECK-NEXT: %[[BITS:.*]] = qpu.to_bits %[[M]] : !qpu.measurement<1> to tensor<1xi1>
// CHECK-NEXT: %[[BIT:.*]] = tensor.extract %[[BITS]][%[[I0]]] : tensor<1xi1>
// CHECK-NEXT: memref.store %[[BIT]], %[[FLAGS]][%[[I1]]] : memref<4xi1>
// CHECK-NEXT: %[[A:.*]] = memref.load %[[FLAGS]][%[[I0]]] : memref<4xi1>
// CHECK-NEXT: %[[B:.*]] = memref.load %[[FLAGS]][%[[I1]]] : memref<4xi1>
// CHECK-NEXT: %[[XOR:.*]] = arith.xori %[[A]], %[[B]] : i1
// CHECK-NEXT: memref.store %[[XOR]], %[[FLAGS]][%[[I3]]] : memref<4xi1>
// CHECK: qpu.return %[[FLAGS]] : memref<4xi1>
qpu.module @program {
  qpu.circuit @flags() -> memref<4xi1> {
    %i0 = arith.constant 0 : index
    %i1 = arith.constant 1 : index
    %i2 = arith.constant 2 : index
    %i3 = arith.constant 3 : index
    %zero = arith.constant false
    %one = arith.constant true
    %flags = memref.alloc() : memref<4xi1>
    memref.store %zero, %flags[%i0] : memref<4xi1>
    memref.store %one, %flags[%i1] : memref<4xi1>
    memref.store %zero, %flags[%i2] : memref<4xi1>
    memref.store %one, %flags[%i3] : memref<4xi1>
    %q = qillr.alloc : !qillr.qreg<1>
    qillr.reset %q : !qillr.qreg<1>
    %m = qillr.measure %q : (!qillr.qreg<1>) -> !qpu.measurement<1>
    %bits = qpu.to_bits %m : !qpu.measurement<1> to tensor<1xi1>
    %bit = tensor.extract %bits[%i0] : tensor<1xi1>
    memref.store %bit, %flags[%i1] : memref<4xi1>
    %a = memref.load %flags[%i0] : memref<4xi1>
    %b = memref.load %flags[%i1] : memref<4xi1>
    %xor = arith.xori %a, %b : i1
    memref.store %xor, %flags[%i3] : memref<4xi1>
    qillr.dealloc %q : !qillr.qreg<1>
    qpu.return %flags : memref<4xi1>
  }
}

// Delayed reads retain two different outcomes in reversed logical order.
func.func @late_reads() -> (tensor<2xi1>, tensor<2xi1>) {
  %q = qillr.alloc : !qillr.qreg<2>
  qillr.reset %q : !qillr.qreg<2>
  %q0 = qillr.subview %q[0] : !qillr.qreg<2> -> !qillr.qreg<1>
  %reverse = qillr.subview %q[1] [0] [-1] : !qillr.qreg<2> -> !qillr.qreg<2>
  qillr.X %q0 : !qillr.qreg<1>
  %old = qillr.measure %reverse : (!qillr.qreg<2>) -> !qpu.measurement<2>
  qillr.reset %q : !qillr.qreg<2>
  %new = qillr.measure %reverse : (!qillr.qreg<2>) -> !qpu.measurement<2>
  %a = qpu.to_bits %old : !qpu.measurement<2> to tensor<2xi1>
  %b = qpu.to_bits %new : !qpu.measurement<2> to tensor<2xi1>
  qillr.dealloc %q : !qillr.qreg<2>
  return %a, %b : tensor<2xi1>, tensor<2xi1>
}

// A partial classical update preserves an earlier tensor and untouched nonzero
// elements. No result-register aliases participate in the update.
func.func @classical_snapshot() -> (tensor<4xi1>, tensor<4xi1>) {
  %initial = arith.constant dense<[false, true, false, true]> : tensor<4xi1>
  %q = qillr.alloc : !qillr.qreg<1>
  qillr.reset %q : !qillr.qreg<1>
  %m = qillr.measure %q : (!qillr.qreg<1>) -> !qpu.measurement<1>
  %bits = qpu.to_bits %m : !qpu.measurement<1> to tensor<1xi1>
  %updated = tensor.insert_slice %bits into %initial[1] [1] [1] : tensor<1xi1> into tensor<4xi1>
  qillr.dealloc %q : !qillr.qreg<1>
  return %initial, %updated : tensor<4xi1>, tensor<4xi1>
}

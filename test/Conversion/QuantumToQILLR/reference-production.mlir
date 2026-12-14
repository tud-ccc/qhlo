// RUN: quantum-opt %s --convert-quantum-to-qillr | FileCheck %s --implicit-check-not=inputAccesses --implicit-check-not=resultAccesses --implicit-check-not=argumentAccesses --implicit-check-not=controlAccesses --implicit-check-not=targetAccesses --implicit-check-not='!quantum.' --implicit-check-not=unrealized_conversion_cast
// RUN: quantum-opt %s --convert-quantum-to-qillr --canonicalize | FileCheck %s --implicit-check-not=inputAccesses --implicit-check-not=resultAccesses --implicit-check-not=argumentAccesses --implicit-check-not='!quantum.' --implicit-check-not=unrealized_conversion_cast

// Earlier measurement values remain snapshots even when read after another measurement.
// CHECK-LABEL: func.func @snapshots()
func.func @snapshots() -> (tensor<1xi1>, tensor<1xi1>, tensor<1xi1>) {
  // CHECK: %[[Q:.*]] = qillr.alloc : !qillr.qreg<1>
  %q = quantum.alloc : !quantum.qubit<1>
  // CHECK: %[[R1:.*]] = qillr.measure %[[Q]] : (!qillr.qreg<1>) -> !qpu.measurement<1>
  %m1, %q1 = quantum.measure %q : (!quantum.qubit<1>) -> (!qpu.measurement<1>, !quantum.qubit<1>)
  // CHECK: %[[OLD:.*]] = qpu.to_bits %[[R1]] : !qpu.measurement<1> to tensor<1xi1>
  %old = qpu.to_bits %m1 : !qpu.measurement<1> to tensor<1xi1>
  // CHECK: %[[R2:.*]] = qillr.measure %[[Q]] : (!qillr.qreg<1>) -> !qpu.measurement<1>
  %m2, %q2 = quantum.measure %q1 : (!quantum.qubit<1>) -> (!qpu.measurement<1>, !quantum.qubit<1>)
  // CHECK: %[[AGAIN:.*]] = qpu.to_bits %[[R1]] : !qpu.measurement<1> to tensor<1xi1>
  %again = qpu.to_bits %m1 : !qpu.measurement<1> to tensor<1xi1>
  // CHECK: %[[NEW:.*]] = qpu.to_bits %[[R2]] : !qpu.measurement<1> to tensor<1xi1>
  %new = qpu.to_bits %m2 : !qpu.measurement<1> to tensor<1xi1>
  // CHECK: return %[[OLD]], %[[AGAIN]], %[[NEW]] : tensor<1xi1>, tensor<1xi1>, tensor<1xi1>
  return %old, %again, %new : tensor<1xi1>, tensor<1xi1>, tensor<1xi1>
}

// CHECK-LABEL: func.func @untouched_slots(
// CHECK-SAME: %[[INITIAL:[^:]+]]: tensor<8xi1>)
func.func @untouched_slots(%initial: tensor<8xi1>) -> (tensor<8xi1>, tensor<8xi1>) {
  %q = quantum.alloc : !quantum.qubit<3>
  %m, %next = quantum.measure %q : (!quantum.qubit<3>) -> (!qpu.measurement<3>, !quantum.qubit<3>)
  // CHECK: %[[R:.*]] = qillr.measure %{{.*}} : (!qillr.qreg<3>) -> !qpu.measurement<3>
  // CHECK: %[[BITS:.*]] = qpu.to_bits %[[R]] : !qpu.measurement<3> to tensor<3xi1>
  %bits = qpu.to_bits %m : !qpu.measurement<3> to tensor<3xi1>
  // CHECK: %[[UPDATED:.*]] = tensor.insert_slice %[[BITS]] into %[[INITIAL]][1] [3] [2] : tensor<3xi1> into tensor<8xi1>
  %updated = tensor.insert_slice %bits into %initial[1] [3] [2] : tensor<3xi1> into tensor<8xi1>
  // CHECK: return %[[INITIAL]], %[[UPDATED]] : tensor<8xi1>, tensor<8xi1>
  return %initial, %updated : tensor<8xi1>, tensor<8xi1>
}

// Circuit boundaries and return extents describe logical references.
qpu.module @boundaries {
  // CHECK-LABEL: qpu.circuit @selection(
  // CHECK-SAME: %[[Q:[^:]+]]: !qillr.qreg<4>) -> !qillr.qreg<2>
  qpu.circuit @selection(%q: !quantum.qubit<4>) -> !quantum.qubit<2> {
    %a, %b = quantum.split %q : (!quantum.qubit<4>) -> (!quantum.qubit<2>, !quantum.qubit<2>)
    // CHECK: %[[TAIL:.*]] = qillr.subview %[[Q]][2] [3] : !qillr.qreg<4> -> !qillr.qreg<2>
    // CHECK: qpu.return %[[TAIL]] : !qillr.qreg<2>
    qpu.return %b : !quantum.qubit<2>
  }
}

qpu.module @readout {
  // CHECK-LABEL: qpu.circuit @pair(
  // CHECK-SAME: %[[PAIR:[^:]+]]: !qillr.qreg<2>) -> tensor<2xi1>
  qpu.circuit @pair(%q: !quantum.qubit<2>) -> tensor<2xi1> {
    %m, %next = quantum.measure %q : (!quantum.qubit<2>) -> (!qpu.measurement<2>, !quantum.qubit<2>)
    %bits = qpu.to_bits %m : !qpu.measurement<2> to tensor<2xi1>
    qpu.return %bits : tensor<2xi1>
  }
}

// CHECK-LABEL: func.func @execute_selection()
func.func @execute_selection() -> tensor<2xi1> {
  // CHECK: %[[ROOT:.*]] = qillr.alloc : !qillr.qreg<4>
  %q = quantum.alloc : !quantum.qubit<4>
  %head, %tail = quantum.split %q : (!quantum.qubit<4>) -> (!quantum.qubit<2>, !quantum.qubit<2>)
  // CHECK: %[[OUT:.*]] = tensor.empty() : tensor<2xi1>
  %out = tensor.empty() : tensor<2xi1>
  // CHECK: %[[VIEW:.*]] = qillr.subview %[[ROOT]][2] [3] : !qillr.qreg<4> -> !qillr.qreg<2>
  // CHECK: %[[RESULT:.*]] = qpu.execute @readout::@pair ins (%[[VIEW]] : !qillr.qreg<2>) outs (%[[OUT]] : tensor<2xi1>)
  %result = qpu.execute @readout::@pair ins(%tail : !quantum.qubit<2>) outs(%out : tensor<2xi1>)
  // CHECK: return %[[RESULT]] : tensor<2xi1>
  return %result : tensor<2xi1>
}

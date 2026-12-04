// RUN: quantum-opt %s --convert-quantum-to-qillr | FileCheck %s --implicit-check-not='!quantum.' --implicit-check-not='"quantum.' --implicit-check-not='unrealized_conversion_cast'

// Lower the circuit body while preserving its classical host interface.
// CHECK-LABEL: qpu.module @program
// CHECK: qpu.circuit @readout(%[[ANGLE:.*]]: f64) -> tensor<1xi1> {
// CHECK-NEXT: %[[Q:.*]] = qillr.alloc : !qillr.qreg<1>
// CHECK-NEXT: qillr.Rz(%[[ANGLE]]) %[[Q]][0] : !qillr.qreg<1>
// CHECK: %[[BITS:.*]] = qpu.to_bits %{{.*}} : !qillr.rreg<1> to tensor<1xi1>
// CHECK: qpu.return %[[BITS]] : tensor<1xi1>
qpu.module @program {
  qpu.circuit @readout(%angle: f64) -> tensor<1xi1> {
    %q = "quantum.alloc"() : () -> !quantum.qubit<1>
    %rotated = "quantum.Rz"(%q, %angle) : (!quantum.qubit<1>, f64) -> !quantum.qubit<1>
    %m, %next = "quantum.measure"(%rotated) : (!quantum.qubit<1>) -> (!quantum.measurement<1>, !quantum.qubit<1>)
    %bits = qpu.to_bits %m : !quantum.measurement<1> to tensor<1xi1>
    "quantum.deallocate"(%next) : (!quantum.qubit<1>) -> ()
    qpu.return %bits : tensor<1xi1>
  }
}

// CHECK-LABEL: func.func @main(
// CHECK-SAME: %[[INPUT:.*]]: f64) -> tensor<1xi1> {
// CHECK-NEXT: %[[BUFFER:.*]] = tensor.empty() : tensor<1xi1>
// CHECK-NEXT: %[[RESULT:.*]] = qpu.execute @program::@readout ins (%[[INPUT]] : f64) outs (%[[BUFFER]] : tensor<1xi1>)
// CHECK-NEXT: return %[[RESULT]] : tensor<1xi1>
func.func @main(%angle: f64) -> tensor<1xi1> {
  %buffer = tensor.empty() : tensor<1xi1>
  %result = qpu.execute @program::@readout ins(%angle : f64) outs(%buffer : tensor<1xi1>)
  return %result : tensor<1xi1>
}

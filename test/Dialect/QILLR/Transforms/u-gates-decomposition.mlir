// RUN: quantum-opt --qillr-decompose-ugates %s | FileCheck %s

module {
  // CHECK-LABEL: func.func @decompose_u3_to_zyz(
  // CHECK-SAME: %[[T:.+]]:{{.*}}, %[[P:.+]]:{{.*}}, %[[L:.+]]:{{.*}}) -> !qillr.qreg<1> {
  func.func @decompose_u3_to_zyz(%theta : f64, %phi : f64, %lambda : f64) -> !qillr.qreg<1> {
    // CHECK: %[[Q:.+]] = "qillr.alloc"() : () -> !qillr.qreg<1>
    %q = "qillr.alloc"() : () -> !qillr.qreg<1>
    // Rotations on the same qubit must preserve the decomposition order.
    // CHECK-NEXT: "qillr.Rz"(%[[Q]], %[[P]]) <{index = [0]}> : (!qillr.qreg<1>, f64) -> ()
    // CHECK-NEXT: "qillr.Ry"(%[[Q]], %[[T]]) <{index = [0]}> : (!qillr.qreg<1>, f64) -> ()
    // CHECK-NEXT: "qillr.Rz"(%[[Q]], %[[L]]) <{index = [0]}> : (!qillr.qreg<1>, f64) -> ()
    // CHECK-NOT: "qillr.U3"
    "qillr.U3"(%q, %theta, %phi, %lambda) <{index = [0]}> : (!qillr.qreg<1>, f64, f64, f64) -> ()

    // CHECK-NEXT: return %[[Q]] : !qillr.qreg<1>
    return %q : !qillr.qreg<1>
  }
}

// Grouped access must survive decomposition without being scalarized.
func.func @grouped_u3(%a: !qillr.qreg<8>, %b: !qillr.qreg<4>, %theta: f64, %phi: f64, %lambda: f64) {
  // CHECK-LABEL: @grouped_u3
  // CHECK: "qillr.Rz"(%{{.*}}, %{{.*}}, %{{.*}}) <{index = [], inputAccesses = [#qillr.range<start = 1, stop = 5, stride = 2>, 0 : index]}>
  // CHECK-NEXT: "qillr.Ry"(%{{.*}}, %{{.*}}, %{{.*}}) <{index = [], inputAccesses = [#qillr.range<start = 1, stop = 5, stride = 2>, 0 : index]}>
  // CHECK-NEXT: "qillr.Rz"(%{{.*}}, %{{.*}}, %{{.*}}) <{index = [], inputAccesses = [#qillr.range<start = 1, stop = 5, stride = 2>, 0 : index]}>
  "qillr.U3"(%a, %b, %theta, %phi, %lambda) <{
    inputAccesses = [#qillr.range<start = 1, stop = 5, stride = 2>, 0 : index]
  }> : (!qillr.qreg<8>, !qillr.qreg<4>, f64, f64, f64) -> ()
  return
}

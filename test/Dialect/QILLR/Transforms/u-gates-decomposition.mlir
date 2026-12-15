// RUN: quantum-opt --qillr-decompose-ugates %s | FileCheck %s

module {
  // CHECK-LABEL: func.func @decompose_u3_to_zyz(
  // CHECK-SAME: %[[T:.+]]:{{.*}}, %[[P:.+]]:{{.*}}, %[[L:.+]]:{{.*}}) -> !qillr.qreg<1> {
  func.func @decompose_u3_to_zyz(%theta : f64, %phi : f64, %lambda : f64) -> !qillr.qreg<1> {
    // CHECK: %[[Q:.+]] = qillr.alloc : !qillr.qreg<1>
    %q = "qillr.alloc"() : () -> !qillr.qreg<1>
    // Rotations on the same qubit must preserve the decomposition order.
    // CHECK-NEXT: qillr.Rz(%[[P]]) %[[Q]] : !qillr.qreg<1>
    // CHECK-NEXT: qillr.Ry(%[[T]]) %[[Q]] : !qillr.qreg<1>
    // CHECK-NEXT: qillr.Rz(%[[L]]) %[[Q]] : !qillr.qreg<1>
    // CHECK-NOT: qillr.U3
    "qillr.U3"(%q, %theta, %phi, %lambda) : (!qillr.qreg<1>, f64, f64, f64) -> ()

    // CHECK-NEXT: return %[[Q]] : !qillr.qreg<1>
    return %q : !qillr.qreg<1>
  }
}

// Grouped access must survive decomposition without being scalarized.
func.func @grouped_u3(%a: !qillr.qreg<8>, %b: !qillr.qreg<4>, %theta: f64, %phi: f64, %lambda: f64) {
  // CHECK-LABEL: @grouped_u3
  // CHECK: %[[AS:.*]] = qillr.subview %{{.*}}[1] [5] [2] : !qillr.qreg<8> -> !qillr.qreg<3>
  // CHECK: %[[BS:.*]] = qillr.subview %{{.*}}[0] : !qillr.qreg<4> -> !qillr.qreg<1>
  // CHECK: %[[REF:.*]] = qillr.concat %[[AS]], %[[BS]] : (!qillr.qreg<3>, !qillr.qreg<1>) -> !qillr.qreg<4>
  // CHECK-NEXT: qillr.Rz(%{{.*}}) %[[REF]] : !qillr.qreg<4>
  // CHECK-NEXT: qillr.Ry(%{{.*}}) %[[REF]] : !qillr.qreg<4>
  // CHECK-NEXT: qillr.Rz(%{{.*}}) %[[REF]] : !qillr.qreg<4>
  %as = qillr.subview %a[1] [5] [2] : !qillr.qreg<8> -> !qillr.qreg<3>
  %bs = qillr.subview %b[0] : !qillr.qreg<4> -> !qillr.qreg<1>
  %ref = qillr.concat %as, %bs : (!qillr.qreg<3>, !qillr.qreg<1>) -> !qillr.qreg<4>
  qillr.U3(%theta, %phi, %lambda) %ref : !qillr.qreg<4>
  return
}

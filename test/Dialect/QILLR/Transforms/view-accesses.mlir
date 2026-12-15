// RUN: quantum-opt %s | quantum-opt | FileCheck %s

// CHECK-LABEL: func.func @through_views(
func.func @through_views(%q: !qillr.qreg<6>) {
  %even = qillr.subview %q[0] [4] [2] : !qillr.qreg<6> -> !qillr.qreg<3>
  %odd = qillr.subview %q[5] [1] [-2] : !qillr.qreg<6> -> !qillr.qreg<3>
  %both = qillr.concat %even, %odd : (!qillr.qreg<3>, !qillr.qreg<3>) -> !qillr.qreg<6>
  // Logical positions 5, 3, 1 map to root positions 1, 5, 2.
  // CHECK: %[[BOTH:.*]] = qillr.concat %{{.*}}, %{{.*}} : (!qillr.qreg<3>, !qillr.qreg<3>) -> !qillr.qreg<6>
  // CHECK: %[[SELECTED:.*]] = qillr.subview %[[BOTH]][5] [1] [-2] : !qillr.qreg<6> -> !qillr.qreg<3>
  %selected = qillr.subview %both[5] [1] [-2] : !qillr.qreg<6> -> !qillr.qreg<3>
  // CHECK: %[[ONE:.*]] = qillr.subview %[[SELECTED]][1] : !qillr.qreg<3> -> !qillr.qreg<1>
  %one = qillr.subview %selected[1] : !qillr.qreg<3> -> !qillr.qreg<1>
  // CHECK: qillr.H %[[ONE]] : !qillr.qreg<1>
  qillr.H %one : !qillr.qreg<1>
  // CHECK: %[[M:.*]] = qillr.measure %[[SELECTED]] : (!qillr.qreg<3>) -> !qpu.measurement<3>
  %m = qillr.measure %selected : (!qillr.qreg<3>) -> !qpu.measurement<3>
  return
}

// RUN: quantum-opt %s | quantum-opt | FileCheck %s

qillr.gate @foo(!qillr.qreg<1>)
// CHECK-LABEL: func.func @views(
func.func @views(%q: !qillr.qreg<6>) {
  // CHECK: %[[EVEN:.*]] = qillr.subview %{{.*}}[0] [4] [2] : !qillr.qreg<6> -> !qillr.qreg<3>
  %even = qillr.subview %q[0] [4] [2] : !qillr.qreg<6> -> !qillr.qreg<3>
  // CHECK: %[[ODD:.*]] = qillr.subview %{{.*}}[5] [1] [-2] : !qillr.qreg<6> -> !qillr.qreg<3>
  %odd = qillr.subview %q[5] [1] [-2] : !qillr.qreg<6> -> !qillr.qreg<3>
  // CHECK: %[[ALL:.*]] = qillr.concat %[[EVEN]], %[[ODD]] : (!qillr.qreg<3>, !qillr.qreg<3>) -> !qillr.qreg<6>
  %all = qillr.concat %even, %odd : (!qillr.qreg<3>, !qillr.qreg<3>) -> !qillr.qreg<6>
  // CHECK: %[[ONE:.*]] = qillr.subview %[[ALL]][3] : !qillr.qreg<6> -> !qillr.qreg<1>
  %one = qillr.subview %all[3] : !qillr.qreg<6> -> !qillr.qreg<1>
  // CHECK: qillr.call @foo(%[[ONE]]) : (!qillr.qreg<1>) -> ()
  qillr.call @foo(%one) : (!qillr.qreg<1>) -> ()
  // CHECK: %[[M:.*]] = qillr.measure %[[EVEN]] : (!qillr.qreg<3>) -> !qpu.measurement<3>
  %m = qillr.measure %even : (!qillr.qreg<3>) -> !qpu.measurement<3>
  // CHECK: qpu.to_bits %[[M]] : !qpu.measurement<3> to tensor<3xi1>
  %bits = qpu.to_bits %m : !qpu.measurement<3> to tensor<3xi1>
  return
}

// CHECK-LABEL: func.func @short_views(
func.func @short_views(%q: !qillr.qreg<6>) {
  // CHECK: qillr.subview %{{.*}}[3] : !qillr.qreg<6> -> !qillr.qreg<1>
  %one = qillr.subview %q[3] : !qillr.qreg<6> -> !qillr.qreg<1>
  // CHECK: qillr.subview %{{.*}}[1] [2] : !qillr.qreg<6> -> !qillr.qreg<2>
  %two = qillr.subview %q[1] [2] : !qillr.qreg<6> -> !qillr.qreg<2>
  // CHECK: qillr.subview %{{.*}}[0] [0] [2] : !qillr.qreg<6> -> !qillr.qreg<1>
  %stride = qillr.subview %q[0] [0] [2] : !qillr.qreg<6> -> !qillr.qreg<1>
  // CHECK: qillr.subview %{{.*}}[2] : !qillr.qreg<6> -> !qillr.qreg<1>
  %generic = "qillr.subview"(%q) <{start = 2 : i64, stop = 2 : i64}> : (!qillr.qreg<6>) -> !qillr.qreg<1>
  return
}

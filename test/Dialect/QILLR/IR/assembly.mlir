// RUN: quantum-opt %s | FileCheck %s
// RUN: quantum-opt %s | quantum-opt | FileCheck %s
// RUN: quantum-opt %s --mlir-print-op-generic | quantum-opt | FileCheck %s

qillr.gate @custom(%q: !qillr.qreg<1>) {
  // CHECK: qillr.X %{{.*}} : !qillr.qreg<1>
  qillr.X %q : !qillr.qreg<1>
  qillr.return
}

// CHECK-LABEL: func.func @references(
// CHECK-SAME: %[[THETA:[^:]+]]: f64
func.func @references(%theta: f64) {
  // CHECK: qillr.init
  qillr.init
  %seed = arith.constant 42 : i64
  // CHECK: qillr.seed %{{.*}}
  qillr.seed %seed
  // CHECK: %[[A:.*]] = qillr.alloc : !qillr.qreg<8>
  %a = qillr.alloc : !qillr.qreg<8>
  // CHECK: %[[B:.*]] = qillr.alloc : !qillr.qreg<4>
  %b = qillr.alloc : !qillr.qreg<4>
  // CHECK: %[[T:.*]] = qillr.alloc : !qillr.qreg<6>
  %t = qillr.alloc : !qillr.qreg<6>
  // CHECK: %[[AS:.*]] = qillr.subview %[[A]][1] [5] [2] : !qillr.qreg<8> -> !qillr.qreg<3>
  %as = qillr.subview %a[1] [5] [2] : !qillr.qreg<8> -> !qillr.qreg<3>
  // CHECK: %[[BS:.*]] = qillr.subview %[[B]][0] [2] : !qillr.qreg<4> -> !qillr.qreg<3>
  %bs = qillr.subview %b[0] [2] : !qillr.qreg<4> -> !qillr.qreg<3>
  // CHECK: %[[BOTH:.*]] = qillr.concat %[[AS]], %[[BS]] : (!qillr.qreg<3>, !qillr.qreg<3>) -> !qillr.qreg<6>
  %both = qillr.concat %as, %bs : (!qillr.qreg<3>, !qillr.qreg<3>) -> !qillr.qreg<6>
  // CHECK: qillr.CNOT %[[BOTH]], %[[T]] : !qillr.qreg<6>, !qillr.qreg<6>
  qillr.CNOT %both, %t : !qillr.qreg<6>, !qillr.qreg<6>
  // CHECK: qillr.H %[[AS]] {note = "keep me"} : !qillr.qreg<3>
  qillr.H %as {note = "keep me"} : !qillr.qreg<3>
  // CHECK: %[[ONE:.*]] = qillr.subview %[[A]][0] : !qillr.qreg<8> -> !qillr.qreg<1>
  %one = qillr.subview %a[0] : !qillr.qreg<8> -> !qillr.qreg<1>
  // CHECK: qillr.Rz(%[[THETA]]) %[[BOTH]] : !qillr.qreg<6>
  qillr.Rz(%theta) %both : !qillr.qreg<6>
  // CHECK: qillr.U3(%[[THETA]], %[[THETA]], %[[THETA]]) %[[ONE]] : !qillr.qreg<1>
  qillr.U3(%theta, %theta, %theta) %one : !qillr.qreg<1>
  // CHECK: qillr.U2(%[[THETA]], %[[THETA]]) %[[ONE]] : !qillr.qreg<1>
  qillr.U2(%theta, %theta) %one : !qillr.qreg<1>
  // CHECK: qillr.CRz(%[[THETA]]) %[[ONE]], %[[B]] : !qillr.qreg<1>, !qillr.qreg<4>
  qillr.CRz(%theta) %one, %b : !qillr.qreg<1>, !qillr.qreg<4>
  // Use matching nonsingleton extents, with extent-one controls broadcast.
  %t3 = qillr.subview %t[0] [2] : !qillr.qreg<6> -> !qillr.qreg<3>
  // CHECK: qillr.CCX %[[ONE]], %[[BS]], %{{.*}} : !qillr.qreg<1>, !qillr.qreg<3>, !qillr.qreg<3>
  qillr.CCX %one, %bs, %t3 : !qillr.qreg<1>, !qillr.qreg<3>, !qillr.qreg<3>
  // CHECK: %[[REVERSE:.*]] = qillr.subview %[[B]][3] [0] [-1] : !qillr.qreg<4> -> !qillr.qreg<4>
  %reverse = qillr.subview %b[3] [0] [-1] : !qillr.qreg<4> -> !qillr.qreg<4>
  // CHECK: qillr.reset %[[REVERSE]] : !qillr.qreg<4>
  qillr.reset %reverse : !qillr.qreg<4>
  // CHECK: %[[R:.*]] = qillr.measure %[[T]] : (!qillr.qreg<6>) -> !qpu.measurement<6>
  %r = qillr.measure %t : (!qillr.qreg<6>) -> !qpu.measurement<6>
  // CHECK: qillr.barrier %[[ONE]], %[[B]], %[[T]], %[[ONE]] : !qillr.qreg<1>, !qillr.qreg<4>, !qillr.qreg<6>, !qillr.qreg<1>
  qillr.barrier %one, %b, %t, %one : !qillr.qreg<1>, !qillr.qreg<4>, !qillr.qreg<6>, !qillr.qreg<1>
  // CHECK: qillr.call @custom(%[[ONE]]) : (!qillr.qreg<1>) -> ()
  qillr.call @custom(%one) : (!qillr.qreg<1>) -> ()
  // CHECK: qillr.cswap %[[ONE]], %[[BS]], %{{.*}} : !qillr.qreg<1>, !qillr.qreg<3>, !qillr.qreg<3>
  qillr.cswap %one, %bs, %t3 : !qillr.qreg<1>, !qillr.qreg<3>, !qillr.qreg<3>
  qillr.show_state
  // CHECK: qillr.dealloc %[[A]] : !qillr.qreg<8>
  qillr.dealloc %a : !qillr.qreg<8>
  // CHECK: qillr.dealloc %[[B]] : !qillr.qreg<4>
  qillr.dealloc %b : !qillr.qreg<4>
  return
}

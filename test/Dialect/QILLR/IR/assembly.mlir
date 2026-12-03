// RUN: quantum-opt %s | FileCheck %s
// RUN: quantum-opt %s | quantum-opt | FileCheck %s
// RUN: quantum-opt %s --mlir-print-op-generic | quantum-opt | FileCheck %s

module {
  // CHECK-LABEL: qillr.gate @custom
  qillr.gate @custom(%q: !qillr.qreg<1>) {
    // CHECK: qillr.X %{{.*}}[0] : !qillr.qreg<1>
    qillr.X %q[0] : !qillr.qreg<1>
    // CHECK-NEXT: qillr.return
    qillr.return
  }

  // CHECK-LABEL: func.func @main
  func.func @main() {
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
    // CHECK: %[[R:.*]] = qillr.ralloc : !qillr.rreg<6>
    %r = qillr.ralloc : !qillr.rreg<6>
    %single = qillr.alloc : !qillr.qreg<1>
    %theta = arith.constant 0.5 : f64

    // CHECK: qillr.CNOT (%[[A]][1:2:5], %[[B]][0:1:2]), %[[T]] : !qillr.qreg<8>, !qillr.qreg<4>, !qillr.qreg<6>
    qillr.CNOT (%a[1:2:5], %b[0:1:2]), %t
      : !qillr.qreg<8>, !qillr.qreg<4>, !qillr.qreg<6>
    // CHECK: qillr.CNOT %[[A]][0], %[[B]] : !qillr.qreg<8>, !qillr.qreg<4>
    qillr.CNOT %a[0], %b : !qillr.qreg<8>, !qillr.qreg<4>
    // A two-field range has stride one, and is distinct from a scalar.
    // CHECK: qillr.H %[[A]][1:1:5] {note = "keep me"} : !qillr.qreg<8>
    qillr.H %a[1:5] {note = "keep me"} : !qillr.qreg<8>
    // CHECK: qillr.H %[[A]][1:1:1] : !qillr.qreg<8>
    qillr.H %a[1:1] : !qillr.qreg<8>
    // CHECK: qillr.H (%[[A]], %[[B]][0]) : !qillr.qreg<8>, !qillr.qreg<4>
    qillr.H (%a, %b[0]) : !qillr.qreg<8>, !qillr.qreg<4>
    // CHECK: qillr.Rz(%{{.*}}) (%[[A]][1:2:5], %[[B]][0]) : !qillr.qreg<8>, !qillr.qreg<4>
    qillr.Rz(%theta) (%a[1:2:5], %b[0]) : !qillr.qreg<8>, !qillr.qreg<4>
    // CHECK: qillr.U3(%{{.*}}, %{{.*}}, %{{.*}}) %[[A]][0] : !qillr.qreg<8>
    qillr.U3(%theta, %theta, %theta) %a[0] : !qillr.qreg<8>
    // CHECK: qillr.CRz(%{{.*}}) %[[A]][0], %[[B]] : !qillr.qreg<8>, !qillr.qreg<4>
    qillr.CRz(%theta) %a[0], %b : !qillr.qreg<8>, !qillr.qreg<4>
    // CHECK: qillr.CCX %[[A]][0], %[[B]][0], %[[T]][0]
    qillr.CCX %a[0], %b[0], %t[0] : !qillr.qreg<8>, !qillr.qreg<4>, !qillr.qreg<6>
    // CHECK: qillr.reset %[[B]][3:-1:0] : !qillr.qreg<4>
    qillr.reset %b[3:-1:0] : !qillr.qreg<4>
    // CHECK: qillr.measure %[[T]], %[[R]] : !qillr.qreg<6>, !qillr.rreg<6>
    qillr.measure %t, %r : !qillr.qreg<6>, !qillr.rreg<6>
    // CHECK: qillr.barrier (%[[A]][1], %[[B]][2], %[[T]])
    qillr.barrier (%a[1], %b[2], %t) : !qillr.qreg<8>, !qillr.qreg<4>, !qillr.qreg<6>
    // CHECK: qillr.call @custom(%{{.*}}) : (!qillr.qreg<1>) -> ()
    qillr.call @custom(%single) : (!qillr.qreg<1>) -> ()
    // Legacy barrier indices retain the same selected-operand spelling.
    // CHECK: qillr.barrier (%[[A]][1], %[[B]][2]) : !qillr.qreg<8>, !qillr.qreg<4>
    qillr.barrier (%a, %b) {indices = [1, 2]} : !qillr.qreg<8>, !qillr.qreg<4>
    // CHECK: qillr.U2(%[[THETA:.*]], %[[THETA]]) %[[A]][0] : !qillr.qreg<8>
    qillr.U2(%theta, %theta) %a[0] : !qillr.qreg<8>
    // All three register groups can have more than one backing operand.
    // CHECK: qillr.cswap (%[[A]][0], %[[A]][1]), (%[[B]][0], %[[B]][1]), (%[[T]][0], %[[T]][1]) : !qillr.qreg<8>, !qillr.qreg<8>, !qillr.qreg<4>, !qillr.qreg<4>, !qillr.qreg<6>, !qillr.qreg<6>
    qillr.cswap (%a[0], %a[1]), (%b[0], %b[1]), (%t[0], %t[1])
      : !qillr.qreg<8>, !qillr.qreg<8>, !qillr.qreg<4>, !qillr.qreg<4>, !qillr.qreg<6>, !qillr.qreg<6>
    // CHECK: qillr.show_state
    qillr.show_state
    // CHECK: qillr.deallocate %[[A]] : !qillr.qreg<8>
    qillr.deallocate %a : !qillr.qreg<8>
    // CHECK: qillr.deallocate %[[B]][0] : !qillr.qreg<4>
    qillr.deallocate %b[0] : !qillr.qreg<4>
    return
  }
}

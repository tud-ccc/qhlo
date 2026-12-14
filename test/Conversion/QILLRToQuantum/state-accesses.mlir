// RUN: quantum-opt %s --split-input-file --convert-qillr-to-quantum --convert-qillr-to-quantum --quantum-verify-linearity | FileCheck %s --implicit-check-not=qillr. --implicit-check-not=unrealized_conversion_cast
// RUN: quantum-opt %s --split-input-file --convert-qillr-to-quantum --convert-quantum-to-qillr | FileCheck %s --check-prefix=ROUNDTRIP --implicit-check-not=quantum.

// CHECK-LABEL: func.func @unary(
// CHECK-SAME: %[[THETA:[^:]+]]: f64, %[[PHI:[^:]+]]: f64, %[[LAMBDA:[^:]+]]: f64)
// CHECK-NEXT: %[[Q:.*]] = quantum.alloc : !quantum.qubit<1>
// CHECK-NEXT: %[[H:.*]] = quantum.H %[[Q]] : !quantum.qubit<1>
// CHECK-NEXT: %[[X:.*]] = quantum.X %[[H]] : !quantum.qubit<1>
// CHECK-NEXT: %[[Y:.*]] = quantum.Y %[[X]] : !quantum.qubit<1>
// CHECK-NEXT: %[[Z:.*]] = quantum.Z %[[Y]] : !quantum.qubit<1>
// CHECK-NEXT: %[[S:.*]] = quantum.S %[[Z]] : !quantum.qubit<1>
// CHECK-NEXT: %[[SX:.*]] = quantum.SX %[[S]] : !quantum.qubit<1>
// CHECK-NEXT: %[[SDG:.*]] = quantum.Sdg %[[SX]] : !quantum.qubit<1>
// CHECK-NEXT: %[[T:.*]] = quantum.T %[[SDG]] : !quantum.qubit<1>
// CHECK-NEXT: %[[TDG:.*]] = quantum.Tdg %[[T]] : !quantum.qubit<1>
// CHECK-NEXT: %[[ID:.*]] = quantum.id %[[TDG]] : !quantum.qubit<1>
// CHECK-NEXT: %[[RX:.*]] = quantum.Rx(%[[THETA]]) %[[ID]] : !quantum.qubit<1>
// CHECK-NEXT: %[[RY:.*]] = quantum.Ry(%[[PHI]]) %[[RX]] : !quantum.qubit<1>
// CHECK-NEXT: %[[RZ:.*]] = quantum.Rz(%[[LAMBDA]]) %[[RY]] : !quantum.qubit<1>
// CHECK-NEXT: %[[P:.*]] = quantum.P(%[[THETA]]) %[[RZ]] : !quantum.qubit<1>
// CHECK-NEXT: %[[U1:.*]] = quantum.U1(%[[THETA]]) %[[P]] : !quantum.qubit<1>
// CHECK-NEXT: %[[U2:.*]] = quantum.U2(%[[PHI]], %[[LAMBDA]]) %[[U1]] : !quantum.qubit<1>
// CHECK-NEXT: %[[U3:.*]] = quantum.U3(%[[THETA]], %[[PHI]], %[[LAMBDA]]) %[[U2]] : !quantum.qubit<1>
// CHECK-NEXT: %[[RESET:.*]] = quantum.reset %[[U3]] : !quantum.qubit<1> -> !quantum.qubit<1>
// CHECK-NEXT: quantum.dealloc %[[RESET]] : !quantum.qubit<1>
// CHECK-NEXT: return
// ROUNDTRIP-LABEL: func.func @unary(
// ROUNDTRIP: %[[ROOT:.*]] = qillr.alloc : !qillr.qreg<1>
// ROUNDTRIP: qillr.H %[[ROOT]] : !qillr.qreg<1>
// ROUNDTRIP: qillr.U3({{.*}}) %[[ROOT]] : !qillr.qreg<1>
// ROUNDTRIP: qillr.reset %[[ROOT]] : !qillr.qreg<1>
// ROUNDTRIP: qillr.dealloc %[[ROOT]] : !qillr.qreg<1>
func.func @unary(%theta: f64, %phi: f64, %lambda: f64) {
  %q = qillr.alloc : !qillr.qreg<1>
  qillr.H %q : !qillr.qreg<1>
  qillr.X %q : !qillr.qreg<1>
  qillr.Y %q : !qillr.qreg<1>
  qillr.Z %q : !qillr.qreg<1>
  qillr.S %q : !qillr.qreg<1>
  qillr.SX %q : !qillr.qreg<1>
  qillr.Sdg %q : !qillr.qreg<1>
  qillr.T %q : !qillr.qreg<1>
  qillr.Tdg %q : !qillr.qreg<1>
  qillr.Id %q : !qillr.qreg<1>
  qillr.Rx(%theta) %q : !qillr.qreg<1>
  qillr.Ry(%phi) %q : !qillr.qreg<1>
  qillr.Rz(%lambda) %q : !qillr.qreg<1>
  qillr.P(%theta) %q : !qillr.qreg<1>
  qillr.U1(%theta) %q : !qillr.qreg<1>
  qillr.U2(%phi, %lambda) %q : !qillr.qreg<1>
  qillr.U3(%theta, %phi, %lambda) %q : !qillr.qreg<1>
  qillr.reset %q : !qillr.qreg<1>
  qillr.dealloc %q : !qillr.qreg<1>
  return
}

// Existing classical SSA and circuit/host structure are retained in place.
// CHECK-LABEL: qpu.module @program
// CHECK: qpu.circuit @rotate(%[[ANGLE:[^:]+]]: f64)
// CHECK-NEXT: %[[NEG:.*]] = arith.negf %[[ANGLE]] : f64
// CHECK-NEXT: %[[ALLOC:.*]] = quantum.alloc {label = "owned"} : !quantum.qubit<2>
// CHECK-NEXT: %[[ROT:.*]] = quantum.Rz(%[[NEG]]) %[[ALLOC]] {label = "rotation"} : !quantum.qubit<2>
// CHECK-NEXT: quantum.dealloc %[[ROT]] : !quantum.qubit<2>
// CHECK-NEXT: qpu.return
// ROUNDTRIP-LABEL: qpu.module @program
// ROUNDTRIP: qpu.circuit @rotate(
// ROUNDTRIP: qillr.Rz
qpu.module @program {
  qpu.circuit @rotate(%angle: f64) {
    %neg = arith.negf %angle : f64
    %q = qillr.alloc {label = "owned"} : !qillr.qreg<2>
    qillr.Rz(%neg) %q {label = "rotation"} : !qillr.qreg<2>
    qillr.dealloc %q : !qillr.qreg<2>
    qpu.return
  }
}
// CHECK-LABEL: func.func @host(
// CHECK-SAME: %[[ANGLE:[^:]+]]: f64)
// CHECK-NEXT: qpu.execute @program::@rotate ins (%[[ANGLE]] : f64) outs ()
func.func @host(%angle: f64) {
  qpu.execute @program::@rotate ins(%angle : f64) outs()
  return
}

// -----

// A view built before an update observes that update. Root extent stays five.
// CHECK-LABEL: func.func @aliases()
// CHECK-NEXT: %[[ROOT:.*]] = quantum.alloc : !quantum.qubit<5>
// CHECK-NEXT: %[[S:.*]]:3 = quantum.split %[[ROOT]] : (!quantum.qubit<5>) -> (!quantum.qubit<1>, !quantum.qubit<1>, !quantum.qubit<3>)
// CHECK-NEXT: %[[X:.*]] = quantum.X %[[S]]#1 : !quantum.qubit<1>
// CHECK-NEXT: %[[M:.*]] = quantum.merge %[[S]]#0, %[[X]], %[[S]]#2 : (!quantum.qubit<1>, !quantum.qubit<1>, !quantum.qubit<3>) -> !quantum.qubit<5>
// CHECK-NEXT: %[[T:.*]]:3 = quantum.split %[[M]] : (!quantum.qubit<5>) -> (!quantum.qubit<1>, !quantum.qubit<1>, !quantum.qubit<3>)
// CHECK-NEXT: %[[H:.*]] = quantum.H %[[T]]#1 : !quantum.qubit<1>
// CHECK-NEXT: %[[END:.*]] = quantum.merge %[[T]]#0, %[[H]], %[[T]]#2 : (!quantum.qubit<1>, !quantum.qubit<1>, !quantum.qubit<3>) -> !quantum.qubit<5>
// CHECK-NEXT: quantum.dealloc %[[END]] : !quantum.qubit<5>
// CHECK-NEXT: return
// ROUNDTRIP-LABEL: func.func @aliases()
// ROUNDTRIP-NEXT: %[[A:.*]] = qillr.alloc : !qillr.qreg<5>
// ROUNDTRIP-NEXT: %[[V:.*]] = qillr.subview %[[A]][1] : !qillr.qreg<5> -> !qillr.qreg<1>
// ROUNDTRIP-NEXT: qillr.X %[[V]] : !qillr.qreg<1>
// ROUNDTRIP-NEXT: %[[W:.*]] = qillr.subview %[[A]][1] : !qillr.qreg<5> -> !qillr.qreg<1>
// ROUNDTRIP-NEXT: qillr.H %[[W]] : !qillr.qreg<1>
// ROUNDTRIP-NEXT: qillr.dealloc %[[A]] : !qillr.qreg<5>
func.func @aliases() {
  %q = qillr.alloc : !qillr.qreg<5>
  %v = qillr.subview %q[1] : !qillr.qreg<5> -> !qillr.qreg<1>
  %identity = qillr.subview %v[0] : !qillr.qreg<1> -> !qillr.qreg<1>
  qillr.X %v : !qillr.qreg<1>
  qillr.H %identity : !qillr.qreg<1>
  qillr.dealloc %q : !qillr.qreg<5>
  return
}

// Strided, reverse and nested selections use logical argument order.
// CHECK-LABEL: func.func @ordered()
// CHECK: quantum.alloc : !quantum.qubit<6>
// CHECK: quantum.alloc : !quantum.qubit<2>
// CHECK: quantum.H {{.*}} : !quantum.qubit<3>
// CHECK: quantum.X {{.*}} : !quantum.qubit<3>
// CHECK: quantum.reset {{.*}} : !quantum.qubit<2> -> !quantum.qubit<2>
// ROUNDTRIP-LABEL: func.func @ordered()
// ROUNDTRIP-NEXT: %[[Q:.*]] = qillr.alloc : !qillr.qreg<6>
// ROUNDTRIP-NEXT: %[[R:.*]] = qillr.alloc : !qillr.qreg<2>
// ROUNDTRIP-NEXT: %[[REVERSE:.*]] = qillr.subview %[[Q]][5] [1] [-2] : !qillr.qreg<6> -> !qillr.qreg<3>
// ROUNDTRIP-NEXT: qillr.H %[[REVERSE]] : !qillr.qreg<3>
// ROUNDTRIP-NEXT: %[[RONE:.*]] = qillr.subview %[[R]][1] : !qillr.qreg<2> -> !qillr.qreg<1>
// ROUNDTRIP-NEXT: %[[QREV:.*]] = qillr.subview %[[Q]][5] [3] [-2] : !qillr.qreg<6> -> !qillr.qreg<2>
// ROUNDTRIP-NEXT: %[[CROSS:.*]] = qillr.concat %[[RONE]], %[[QREV]] : (!qillr.qreg<1>, !qillr.qreg<2>) -> !qillr.qreg<3>
// ROUNDTRIP-NEXT: qillr.X %[[CROSS]] : !qillr.qreg<3>
// ROUNDTRIP-NEXT: qillr.reset %[[R]] : !qillr.qreg<2>
func.func @ordered() {
  %q = qillr.alloc : !qillr.qreg<6>
  %r = qillr.alloc : !qillr.qreg<2>
  %odd = qillr.subview %q[1] [5] [2] : !qillr.qreg<6> -> !qillr.qreg<3>
  %rev = qillr.subview %odd[2] [0] [-1] : !qillr.qreg<3> -> !qillr.qreg<3>
  %both = qillr.concat %r, %rev : (!qillr.qreg<2>, !qillr.qreg<3>) -> !qillr.qreg<5>
  %cross = qillr.subview %both[1] [3] : !qillr.qreg<5> -> !qillr.qreg<3>
  qillr.H %rev : !qillr.qreg<3>
  qillr.X %cross : !qillr.qreg<3>
  qillr.reset %r : !qillr.qreg<2>
  qillr.dealloc %q : !qillr.qreg<6>
  qillr.dealloc %r : !qillr.qreg<2>
  return
}

// -----

// Both operands share a root: split it once and retain both untouched wires.
// CHECK-LABEL: func.func @shared_root()
// CHECK-NEXT: %[[Q:.*]] = quantum.alloc : !quantum.qubit<4>
// CHECK-NEXT: %[[S:.*]]:4 = quantum.split %[[Q]] : (!quantum.qubit<4>) -> (!quantum.qubit<1>, !quantum.qubit<1>, !quantum.qubit<1>, !quantum.qubit<1>)
// CHECK-NEXT: %[[CO:.*]], %[[TO:.*]] = quantum.CNOT %[[S]]#0, %[[S]]#2 : !quantum.qubit<1>
// CHECK-NEXT: %[[M:.*]] = quantum.merge %[[CO]], %[[S]]#1, %[[TO]], %[[S]]#3 : (!quantum.qubit<1>, !quantum.qubit<1>, !quantum.qubit<1>, !quantum.qubit<1>) -> !quantum.qubit<4>
// CHECK-NEXT: quantum.dealloc %[[M]] : !quantum.qubit<4>
// CHECK-NEXT: return
// ROUNDTRIP-LABEL: func.func @shared_root()
// ROUNDTRIP-NEXT: %[[R:.*]] = qillr.alloc : !qillr.qreg<4>
// ROUNDTRIP-NEXT: %[[A:.*]] = qillr.subview %[[R]][0] : !qillr.qreg<4> -> !qillr.qreg<1>
// ROUNDTRIP-NEXT: %[[B:.*]] = qillr.subview %[[R]][2] : !qillr.qreg<4> -> !qillr.qreg<1>
// ROUNDTRIP-NEXT: qillr.CNOT %[[A]], %[[B]] : !qillr.qreg<1>, !qillr.qreg<1>
// ROUNDTRIP-NEXT: qillr.dealloc %[[R]] : !qillr.qreg<4>
func.func @shared_root() {
  %q = qillr.alloc : !qillr.qreg<4>
  %a = qillr.subview %q[0] : !qillr.qreg<4> -> !qillr.qreg<1>
  %b = qillr.subview %q[2] : !qillr.qreg<4> -> !qillr.qreg<1>
  qillr.CNOT %a, %b : !qillr.qreg<1>, !qillr.qreg<1>
  qillr.dealloc %q : !qillr.qreg<4>
  return
}

// Adjacent register operands retain their extent instead of scalarizing.
// CHECK-LABEL: func.func @adjacent_registers()
// CHECK-NEXT: %[[Q:.*]] = quantum.alloc : !quantum.qubit<4>
// CHECK-NEXT: %[[S:.*]]:2 = quantum.split %[[Q]] : (!quantum.qubit<4>) -> (!quantum.qubit<2>, !quantum.qubit<2>)
// CHECK-NEXT: %[[CO:.*]], %[[TO:.*]] = quantum.CNOT %[[S]]#0, %[[S]]#1 : !quantum.qubit<2>
// CHECK-NEXT: %[[M:.*]] = quantum.merge %[[CO]], %[[TO]] : (!quantum.qubit<2>, !quantum.qubit<2>) -> !quantum.qubit<4>
// CHECK-NEXT: quantum.dealloc %[[M]] : !quantum.qubit<4>
// CHECK-NEXT: return
// ROUNDTRIP-LABEL: func.func @adjacent_registers()
// ROUNDTRIP: qillr.CNOT %{{.*}}, %{{.*}} : !qillr.qreg<2>, !qillr.qreg<2>
func.func @adjacent_registers() {
  %q = qillr.alloc : !qillr.qreg<4>
  %a = qillr.subview %q[0] [1] : !qillr.qreg<4> -> !qillr.qreg<2>
  %b = qillr.subview %q[2] [3] : !qillr.qreg<4> -> !qillr.qreg<2>
  qillr.CNOT %a, %b : !qillr.qreg<2>, !qillr.qreg<2>
  qillr.dealloc %q : !qillr.qreg<4>
  return
}

// Each logical operand spans both roots, in a different order.
// CHECK-LABEL: func.func @cross_roots()
// CHECK-NEXT: %[[Q:.*]] = quantum.alloc : !quantum.qubit<2>
// CHECK-NEXT: %[[R:.*]] = quantum.alloc : !quantum.qubit<2>
// CHECK-NEXT: %[[QS:.*]]:2 = quantum.split %[[Q]] : (!quantum.qubit<2>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
// CHECK-NEXT: %[[RS:.*]]:2 = quantum.split %[[R]] : (!quantum.qubit<2>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
// CHECK-NEXT: %[[L:.*]] = quantum.merge %[[QS]]#1, %[[RS]]#0 : (!quantum.qubit<1>, !quantum.qubit<1>) -> !quantum.qubit<2>
// CHECK-NEXT: %[[T:.*]] = quantum.merge %[[RS]]#1, %[[QS]]#0 : (!quantum.qubit<1>, !quantum.qubit<1>) -> !quantum.qubit<2>
// CHECK-NEXT: %[[SWL:.*]], %[[SWR:.*]] = quantum.SWAP %[[L]], %[[T]] : !quantum.qubit<2>
// CHECK-NEXT: %[[LS:.*]]:2 = quantum.split %[[SWL]] : (!quantum.qubit<2>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
// CHECK-NEXT: %[[TS:.*]]:2 = quantum.split %[[SWR]] : (!quantum.qubit<2>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
// CHECK-NEXT: %[[QM:.*]] = quantum.merge %[[TS]]#1, %[[LS]]#0 : (!quantum.qubit<1>, !quantum.qubit<1>) -> !quantum.qubit<2>
// CHECK-NEXT: %[[RM:.*]] = quantum.merge %[[LS]]#1, %[[TS]]#0 : (!quantum.qubit<1>, !quantum.qubit<1>) -> !quantum.qubit<2>
// CHECK-NEXT: quantum.dealloc %[[QM]] : !quantum.qubit<2>
// CHECK-NEXT: quantum.dealloc %[[RM]] : !quantum.qubit<2>
// ROUNDTRIP-LABEL: func.func @cross_roots()
// ROUNDTRIP: qillr.swap %{{.*}}, %{{.*}} : !qillr.qreg<2>, !qillr.qreg<2>
func.func @cross_roots() {
  %q = qillr.alloc : !qillr.qreg<2>
  %r = qillr.alloc : !qillr.qreg<2>
  %q0 = qillr.subview %q[0] : !qillr.qreg<2> -> !qillr.qreg<1>
  %q1 = qillr.subview %q[1] : !qillr.qreg<2> -> !qillr.qreg<1>
  %r0 = qillr.subview %r[0] : !qillr.qreg<2> -> !qillr.qreg<1>
  %r1 = qillr.subview %r[1] : !qillr.qreg<2> -> !qillr.qreg<1>
  %lhs = qillr.concat %q1, %r0 : (!qillr.qreg<1>, !qillr.qreg<1>) -> !qillr.qreg<2>
  %rhs = qillr.concat %r1, %q0 : (!qillr.qreg<1>, !qillr.qreg<1>) -> !qillr.qreg<2>
  qillr.swap %lhs, %rhs : !qillr.qreg<2>, !qillr.qreg<2>
  qillr.dealloc %q : !qillr.qreg<2>
  qillr.dealloc %r : !qillr.qreg<2>
  return
}

// Multi-operand models preserve parameter SSA, attributes and operand count.
// CHECK-LABEL: func.func @primitives(
// CHECK-SAME: %[[ANGLE:[^:]+]]: f64)
// CHECK: quantum.CZ %{{.*}}, %{{.*}} : !quantum.qubit<1>
// CHECK: quantum.CRz(%[[ANGLE]]) %{{.*}}, %{{.*}} {label = "rotation"} : !quantum.qubit<1>
// CHECK: quantum.CRy(%[[ANGLE]]) %{{.*}}, %{{.*}} : !quantum.qubit<1>
// CHECK: quantum.CU1(%[[ANGLE]]) %{{.*}}, %{{.*}} : !quantum.qubit<1>
// CHECK: quantum.CCX %{{.*}}, %{{.*}}, %{{.*}} : !quantum.qubit<1>
// CHECK: quantum.CSWAP %{{.*}}, %{{.*}}, %{{.*}} : !quantum.qubit<1>
// ROUNDTRIP-LABEL: func.func @primitives(
// ROUNDTRIP-SAME: %[[ANGLE:[^:]+]]: f64)
// ROUNDTRIP: qillr.Cz %{{.*}}, %{{.*}} : !qillr.qreg<1>, !qillr.qreg<1>
// ROUNDTRIP: qillr.CRz(%[[ANGLE]]) %{{.*}}, %{{.*}} : !qillr.qreg<1>, !qillr.qreg<1>
// ROUNDTRIP: qillr.CRy(%[[ANGLE]]) %{{.*}}, %{{.*}} : !qillr.qreg<1>, !qillr.qreg<1>
// ROUNDTRIP: qillr.CU1(%[[ANGLE]]) %{{.*}}, %{{.*}} : !qillr.qreg<1>, !qillr.qreg<1>
// ROUNDTRIP: qillr.CCX %{{.*}}, %{{.*}}, %{{.*}} : !qillr.qreg<1>, !qillr.qreg<1>, !qillr.qreg<1>
// ROUNDTRIP: qillr.cswap %{{.*}}, %{{.*}}, %{{.*}} : !qillr.qreg<1>, !qillr.qreg<1>, !qillr.qreg<1>
func.func @primitives(%angle: f64) {
  %q = qillr.alloc : !qillr.qreg<3>
  %a = qillr.subview %q[0] : !qillr.qreg<3> -> !qillr.qreg<1>
  %b = qillr.subview %q[1] : !qillr.qreg<3> -> !qillr.qreg<1>
  %c = qillr.subview %q[2] : !qillr.qreg<3> -> !qillr.qreg<1>
  qillr.Cz %a, %b : !qillr.qreg<1>, !qillr.qreg<1>
  qillr.CRz(%angle) %b, %c {label = "rotation"} : !qillr.qreg<1>, !qillr.qreg<1>
  qillr.CRy(%angle) %c, %a : !qillr.qreg<1>, !qillr.qreg<1>
  qillr.CU1(%angle) %a, %b : !qillr.qreg<1>, !qillr.qreg<1>
  qillr.CCX %c, %a, %b : !qillr.qreg<1>, !qillr.qreg<1>, !qillr.qreg<1>
  qillr.cswap %b, %c, %a : !qillr.qreg<1>, !qillr.qreg<1>, !qillr.qreg<1>
  qillr.dealloc %q : !qillr.qreg<3>
  return
}

// The barrier union has heterogeneous pieces and leaves q[0] and q[5] untouched.
// CHECK-LABEL: func.func @barrier_union()
// CHECK-NEXT: %[[Q:.*]] = quantum.alloc : !quantum.qubit<6>
// CHECK-NEXT: %[[R:.*]] = quantum.alloc : !quantum.qubit<3>
// CHECK-NEXT: %[[S:.*]]:5 = quantum.split %[[Q]] : (!quantum.qubit<6>) -> (!quantum.qubit<1>, !quantum.qubit<1>, !quantum.qubit<2>, !quantum.qubit<1>, !quantum.qubit<1>)
// CHECK-NEXT: %[[B:.*]]:4 = quantum.barrier (%[[S]]#1, %[[S]]#2, %[[S]]#3, %[[R]]) {label = "union"} : (!quantum.qubit<1>, !quantum.qubit<2>, !quantum.qubit<1>, !quantum.qubit<3>) -> (!quantum.qubit<1>, !quantum.qubit<2>, !quantum.qubit<1>, !quantum.qubit<3>)
// CHECK-NEXT: %[[M:.*]] = quantum.merge %[[S]]#0, %[[B]]#0, %[[B]]#1, %[[B]]#2, %[[S]]#4 : (!quantum.qubit<1>, !quantum.qubit<1>, !quantum.qubit<2>, !quantum.qubit<1>, !quantum.qubit<1>) -> !quantum.qubit<6>
// CHECK-NEXT: quantum.dealloc %[[M]] : !quantum.qubit<6>
// CHECK-NEXT: quantum.dealloc %[[B]]#3 : !quantum.qubit<3>
// ROUNDTRIP-LABEL: func.func @barrier_union()
// ROUNDTRIP: qillr.barrier %{{.*}}, %{{.*}}, %{{.*}}, %{{.*}} : !qillr.qreg<1>, !qillr.qreg<2>, !qillr.qreg<1>, !qillr.qreg<3>
func.func @barrier_union() {
  %q = qillr.alloc : !qillr.qreg<6>
  %r = qillr.alloc : !qillr.qreg<3>
  %a = qillr.subview %q[1] [3] : !qillr.qreg<6> -> !qillr.qreg<3>
  %b = qillr.subview %q[2] [4] : !qillr.qreg<6> -> !qillr.qreg<3>
  qillr.barrier %a, %b, %a, %r {label = "union"} : !qillr.qreg<3>, !qillr.qreg<3>, !qillr.qreg<3>, !qillr.qreg<3>
  qillr.dealloc %q : !qillr.qreg<6>
  qillr.dealloc %r : !qillr.qreg<3>
  return
}

// Repeated whole-root operands become one forwarded state, not three aliases.
// CHECK-LABEL: func.func @duplicate_barrier()
// CHECK-NEXT: %[[Q:.*]] = quantum.alloc : !quantum.qubit<2>
// CHECK-NEXT: %[[B:.*]] = quantum.barrier (%[[Q]]) : (!quantum.qubit<2>) -> !quantum.qubit<2>
// CHECK-NEXT: quantum.dealloc %[[B]] : !quantum.qubit<2>
// CHECK-NEXT: return
// ROUNDTRIP-LABEL: func.func @duplicate_barrier()
// ROUNDTRIP-NEXT: %[[Q:.*]] = qillr.alloc : !qillr.qreg<2>
// ROUNDTRIP-NEXT: qillr.barrier %[[Q]] : !qillr.qreg<2>
// ROUNDTRIP-NEXT: qillr.dealloc %[[Q]] : !qillr.qreg<2>
func.func @duplicate_barrier() {
  %q = qillr.alloc : !qillr.qreg<2>
  qillr.barrier %q, %q, %q : !qillr.qreg<2>, !qillr.qreg<2>, !qillr.qreg<2>
  qillr.dealloc %q : !qillr.qreg<2>
  return
}

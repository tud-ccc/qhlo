// RUN: quantum-opt %s | FileCheck %s
// RUN: quantum-opt %s | quantum-opt | FileCheck %s
// RUN: quantum-opt %s --mlir-print-op-generic | quantum-opt | FileCheck %s

// CHECK-LABEL: func.func @test_id(
// CHECK-SAME: %[[Q0:[^:]+]]: !quantum.qubit<2>)
// CHECK-NEXT: %{{.*}} = quantum.id %[[Q0]] : !quantum.qubit<2>
func.func @test_id(%q0: !quantum.qubit<2>) -> (!quantum.qubit<2>) {
  %r0 = quantum.id %q0 : !quantum.qubit<2>
  return %r0 : !quantum.qubit<2>
}

// CHECK-LABEL: func.func @test_H(
// CHECK-SAME: %[[Q0:[^:]+]]: !quantum.qubit<2>)
// CHECK-NEXT: %{{.*}} = quantum.H %[[Q0]] : !quantum.qubit<2>
func.func @test_H(%q0: !quantum.qubit<2>) -> (!quantum.qubit<2>) {
  %r0 = quantum.H %q0 : !quantum.qubit<2>
  return %r0 : !quantum.qubit<2>
}

// CHECK-LABEL: func.func @test_X(
// CHECK-SAME: %[[Q0:[^:]+]]: !quantum.qubit<2>)
// CHECK-NEXT: %{{.*}} = quantum.X %[[Q0]] : !quantum.qubit<2>
func.func @test_X(%q0: !quantum.qubit<2>) -> (!quantum.qubit<2>) {
  %r0 = quantum.X %q0 : !quantum.qubit<2>
  return %r0 : !quantum.qubit<2>
}

// CHECK-LABEL: func.func @test_Y(
// CHECK-SAME: %[[Q0:[^:]+]]: !quantum.qubit<2>)
// CHECK-NEXT: %{{.*}} = quantum.Y %[[Q0]] : !quantum.qubit<2>
func.func @test_Y(%q0: !quantum.qubit<2>) -> (!quantum.qubit<2>) {
  %r0 = quantum.Y %q0 : !quantum.qubit<2>
  return %r0 : !quantum.qubit<2>
}

// CHECK-LABEL: func.func @test_Z(
// CHECK-SAME: %[[Q0:[^:]+]]: !quantum.qubit<2>)
// CHECK-NEXT: %{{.*}} = quantum.Z %[[Q0]] : !quantum.qubit<2>
func.func @test_Z(%q0: !quantum.qubit<2>) -> (!quantum.qubit<2>) {
  %r0 = quantum.Z %q0 : !quantum.qubit<2>
  return %r0 : !quantum.qubit<2>
}

// CHECK-LABEL: func.func @test_S(
// CHECK-SAME: %[[Q0:[^:]+]]: !quantum.qubit<2>)
// CHECK-NEXT: %{{.*}} = quantum.S %[[Q0]] : !quantum.qubit<2>
func.func @test_S(%q0: !quantum.qubit<2>) -> (!quantum.qubit<2>) {
  %r0 = quantum.S %q0 : !quantum.qubit<2>
  return %r0 : !quantum.qubit<2>
}

// CHECK-LABEL: func.func @test_SX(
// CHECK-SAME: %[[Q0:[^:]+]]: !quantum.qubit<2>)
// CHECK-NEXT: %{{.*}} = quantum.SX %[[Q0]] : !quantum.qubit<2>
func.func @test_SX(%q0: !quantum.qubit<2>) -> (!quantum.qubit<2>) {
  %r0 = quantum.SX %q0 : !quantum.qubit<2>
  return %r0 : !quantum.qubit<2>
}

// CHECK-LABEL: func.func @test_T(
// CHECK-SAME: %[[Q0:[^:]+]]: !quantum.qubit<2>)
// CHECK-NEXT: %{{.*}} = quantum.T %[[Q0]] : !quantum.qubit<2>
func.func @test_T(%q0: !quantum.qubit<2>) -> (!quantum.qubit<2>) {
  %r0 = quantum.T %q0 : !quantum.qubit<2>
  return %r0 : !quantum.qubit<2>
}

// CHECK-LABEL: func.func @test_Sdg(
// CHECK-SAME: %[[Q0:[^:]+]]: !quantum.qubit<2>)
// CHECK-NEXT: %{{.*}} = quantum.Sdg %[[Q0]] : !quantum.qubit<2>
func.func @test_Sdg(%q0: !quantum.qubit<2>) -> (!quantum.qubit<2>) {
  %r0 = quantum.Sdg %q0 : !quantum.qubit<2>
  return %r0 : !quantum.qubit<2>
}

// CHECK-LABEL: func.func @test_Tdg(
// CHECK-SAME: %[[Q0:[^:]+]]: !quantum.qubit<2>)
// CHECK-NEXT: %{{.*}} = quantum.Tdg %[[Q0]] : !quantum.qubit<2>
func.func @test_Tdg(%q0: !quantum.qubit<2>) -> (!quantum.qubit<2>) {
  %r0 = quantum.Tdg %q0 : !quantum.qubit<2>
  return %r0 : !quantum.qubit<2>
}

// CHECK-LABEL: func.func @test_Rx(
// CHECK-SAME: %[[Q0:[^:]+]]: !quantum.qubit<2>, %[[A0:[^:]+]]: f64)
// CHECK-NEXT: %{{.*}} = quantum.Rx(%[[A0]]) %[[Q0]] : !quantum.qubit<2>
func.func @test_Rx(%q0: !quantum.qubit<2>, %a0: f64) -> (!quantum.qubit<2>) {
  %r0 = quantum.Rx(%a0) %q0 : !quantum.qubit<2>
  return %r0 : !quantum.qubit<2>
}

// CHECK-LABEL: func.func @test_Ry(
// CHECK-SAME: %[[Q0:[^:]+]]: !quantum.qubit<2>, %[[A0:[^:]+]]: f64)
// CHECK-NEXT: %{{.*}} = quantum.Ry(%[[A0]]) %[[Q0]] : !quantum.qubit<2>
func.func @test_Ry(%q0: !quantum.qubit<2>, %a0: f64) -> (!quantum.qubit<2>) {
  %r0 = quantum.Ry(%a0) %q0 : !quantum.qubit<2>
  return %r0 : !quantum.qubit<2>
}

// CHECK-LABEL: func.func @test_Rz(
// CHECK-SAME: %[[Q0:[^:]+]]: !quantum.qubit<2>, %[[A0:[^:]+]]: f64)
// CHECK-NEXT: %{{.*}} = quantum.Rz(%[[A0]]) %[[Q0]] : !quantum.qubit<2>
func.func @test_Rz(%q0: !quantum.qubit<2>, %a0: f64) -> (!quantum.qubit<2>) {
  %r0 = quantum.Rz(%a0) %q0 : !quantum.qubit<2>
  return %r0 : !quantum.qubit<2>
}

// CHECK-LABEL: func.func @test_P(
// CHECK-SAME: %[[Q0:[^:]+]]: !quantum.qubit<2>, %[[A0:[^:]+]]: f64)
// CHECK-NEXT: %{{.*}} = quantum.P(%[[A0]]) %[[Q0]] : !quantum.qubit<2>
func.func @test_P(%q0: !quantum.qubit<2>, %a0: f64) -> (!quantum.qubit<2>) {
  %r0 = quantum.P(%a0) %q0 : !quantum.qubit<2>
  return %r0 : !quantum.qubit<2>
}

// CHECK-LABEL: func.func @test_U1(
// CHECK-SAME: %[[Q0:[^:]+]]: !quantum.qubit<2>, %[[A0:[^:]+]]: f64)
// CHECK-NEXT: %{{.*}} = quantum.U1(%[[A0]]) %[[Q0]] : !quantum.qubit<2>
func.func @test_U1(%q0: !quantum.qubit<2>, %a0: f64) -> (!quantum.qubit<2>) {
  %r0 = quantum.U1(%a0) %q0 : !quantum.qubit<2>
  return %r0 : !quantum.qubit<2>
}

// CHECK-LABEL: func.func @test_U2(
// CHECK-SAME: %[[Q0:[^:]+]]: !quantum.qubit<2>, %[[A0:[^:]+]]: f64, %[[A1:[^:]+]]: f64)
// CHECK-NEXT: %{{.*}} = quantum.U2(%[[A0]], %[[A1]]) %[[Q0]] : !quantum.qubit<2>
func.func @test_U2(%q0: !quantum.qubit<2>, %a0: f64, %a1: f64) -> (!quantum.qubit<2>) {
  %r0 = quantum.U2(%a0, %a1) %q0 : !quantum.qubit<2>
  return %r0 : !quantum.qubit<2>
}

// CHECK-LABEL: func.func @test_U3(
// CHECK-SAME: %[[Q0:[^:]+]]: !quantum.qubit<2>, %[[A0:[^:]+]]: f64, %[[A1:[^:]+]]: f64, %[[A2:[^:]+]]: f64)
// CHECK-NEXT: %{{.*}} = quantum.U3(%[[A0]], %[[A1]], %[[A2]]) %[[Q0]] : !quantum.qubit<2>
func.func @test_U3(%q0: !quantum.qubit<2>, %a0: f64, %a1: f64, %a2: f64) -> (!quantum.qubit<2>) {
  %r0 = quantum.U3(%a0, %a1, %a2) %q0 : !quantum.qubit<2>
  return %r0 : !quantum.qubit<2>
}

// CHECK-LABEL: func.func @test_CNOT(
// CHECK-SAME: %[[Q0:[^:]+]]: !quantum.qubit<2>, %[[Q1:[^:]+]]: !quantum.qubit<2>)
// CHECK-NEXT: %{{.*}} = quantum.CNOT %[[Q0]], %[[Q1]] : !quantum.qubit<2>
func.func @test_CNOT(%q0: !quantum.qubit<2>, %q1: !quantum.qubit<2>) -> (!quantum.qubit<2>, !quantum.qubit<2>) {
  %r0, %r1 = quantum.CNOT %q0, %q1 : !quantum.qubit<2>
  return %r0, %r1 : !quantum.qubit<2>, !quantum.qubit<2>
}

// CHECK-LABEL: func.func @test_CZ(
// CHECK-SAME: %[[Q0:[^:]+]]: !quantum.qubit<2>, %[[Q1:[^:]+]]: !quantum.qubit<2>)
// CHECK-NEXT: %{{.*}} = quantum.CZ %[[Q0]], %[[Q1]] : !quantum.qubit<2>
func.func @test_CZ(%q0: !quantum.qubit<2>, %q1: !quantum.qubit<2>) -> (!quantum.qubit<2>, !quantum.qubit<2>) {
  %r0, %r1 = quantum.CZ %q0, %q1 : !quantum.qubit<2>
  return %r0, %r1 : !quantum.qubit<2>, !quantum.qubit<2>
}

// CHECK-LABEL: func.func @test_SWAP(
// CHECK-SAME: %[[Q0:[^:]+]]: !quantum.qubit<2>, %[[Q1:[^:]+]]: !quantum.qubit<2>)
// CHECK-NEXT: %{{.*}} = quantum.SWAP %[[Q0]], %[[Q1]] : !quantum.qubit<2>
func.func @test_SWAP(%q0: !quantum.qubit<2>, %q1: !quantum.qubit<2>) -> (!quantum.qubit<2>, !quantum.qubit<2>) {
  %r0, %r1 = quantum.SWAP %q0, %q1 : !quantum.qubit<2>
  return %r0, %r1 : !quantum.qubit<2>, !quantum.qubit<2>
}

// CHECK-LABEL: func.func @test_CRz(
// CHECK-SAME: %[[Q0:[^:]+]]: !quantum.qubit<2>, %[[Q1:[^:]+]]: !quantum.qubit<2>, %[[A0:[^:]+]]: f64)
// CHECK-NEXT: %{{.*}} = quantum.CRz(%[[A0]]) %[[Q0]], %[[Q1]] : !quantum.qubit<2>
func.func @test_CRz(%q0: !quantum.qubit<2>, %q1: !quantum.qubit<2>, %a0: f64) -> (!quantum.qubit<2>, !quantum.qubit<2>) {
  %r0, %r1 = quantum.CRz(%a0) %q0, %q1 : !quantum.qubit<2>
  return %r0, %r1 : !quantum.qubit<2>, !quantum.qubit<2>
}

// CHECK-LABEL: func.func @test_CRy(
// CHECK-SAME: %[[Q0:[^:]+]]: !quantum.qubit<2>, %[[Q1:[^:]+]]: !quantum.qubit<2>, %[[A0:[^:]+]]: f64)
// CHECK-NEXT: %{{.*}} = quantum.CRy(%[[A0]]) %[[Q0]], %[[Q1]] : !quantum.qubit<2>
func.func @test_CRy(%q0: !quantum.qubit<2>, %q1: !quantum.qubit<2>, %a0: f64) -> (!quantum.qubit<2>, !quantum.qubit<2>) {
  %r0, %r1 = quantum.CRy(%a0) %q0, %q1 : !quantum.qubit<2>
  return %r0, %r1 : !quantum.qubit<2>, !quantum.qubit<2>
}

// CHECK-LABEL: func.func @test_CU1(
// CHECK-SAME: %[[Q0:[^:]+]]: !quantum.qubit<2>, %[[Q1:[^:]+]]: !quantum.qubit<2>, %[[A0:[^:]+]]: f64)
// CHECK-NEXT: %{{.*}} = quantum.CU1(%[[A0]]) %[[Q0]], %[[Q1]] : !quantum.qubit<2>
func.func @test_CU1(%q0: !quantum.qubit<2>, %q1: !quantum.qubit<2>, %a0: f64) -> (!quantum.qubit<2>, !quantum.qubit<2>) {
  %r0, %r1 = quantum.CU1(%a0) %q0, %q1 : !quantum.qubit<2>
  return %r0, %r1 : !quantum.qubit<2>, !quantum.qubit<2>
}

// CHECK-LABEL: func.func @test_CCX(
// CHECK-SAME: %[[Q0:[^:]+]]: !quantum.qubit<2>, %[[Q1:[^:]+]]: !quantum.qubit<2>, %[[Q2:[^:]+]]: !quantum.qubit<2>)
// CHECK-NEXT: %{{.*}} = quantum.CCX %[[Q0]], %[[Q1]], %[[Q2]] : !quantum.qubit<2>
func.func @test_CCX(%q0: !quantum.qubit<2>, %q1: !quantum.qubit<2>, %q2: !quantum.qubit<2>) -> (!quantum.qubit<2>, !quantum.qubit<2>, !quantum.qubit<2>) {
  %r0, %r1, %r2 = quantum.CCX %q0, %q1, %q2 : !quantum.qubit<2>
  return %r0, %r1, %r2 : !quantum.qubit<2>, !quantum.qubit<2>, !quantum.qubit<2>
}

// CHECK-LABEL: func.func @test_CSWAP(
// CHECK-SAME: %[[Q0:[^:]+]]: !quantum.qubit<2>, %[[Q1:[^:]+]]: !quantum.qubit<2>, %[[Q2:[^:]+]]: !quantum.qubit<2>)
// CHECK-NEXT: %{{.*}} = quantum.CSWAP %[[Q0]], %[[Q1]], %[[Q2]] : !quantum.qubit<2>
func.func @test_CSWAP(%q0: !quantum.qubit<2>, %q1: !quantum.qubit<2>, %q2: !quantum.qubit<2>) -> (!quantum.qubit<2>, !quantum.qubit<2>, !quantum.qubit<2>) {
  %r0, %r1, %r2 = quantum.CSWAP %q0, %q1, %q2 : !quantum.qubit<2>
  return %r0, %r1, %r2 : !quantum.qubit<2>, !quantum.qubit<2>, !quantum.qubit<2>
}

// CHECK-LABEL: func.func @storage() -> !quantum.qubit<5> {
// CHECK-NEXT: %[[Q:.*]] = quantum.alloc : !quantum.qubit<5>
// CHECK-NEXT: %[[S:.*]]:2 = quantum.split %[[Q]] : (!quantum.qubit<5>) -> (!quantum.qubit<2>, !quantum.qubit<3>)
// CHECK-NEXT: %[[R:.*]] = quantum.reset %[[S]]#0 : !quantum.qubit<2> -> !quantum.qubit<2>
// CHECK-NEXT: %[[M:.*]] = quantum.merge %[[R]], %[[S]]#1 : (!quantum.qubit<2>, !quantum.qubit<3>) -> !quantum.qubit<5>
func.func @storage() -> !quantum.qubit<5> {
  %q = quantum.alloc : !quantum.qubit<5>
  %lo, %hi = quantum.split %q : (!quantum.qubit<5>) -> (!quantum.qubit<2>, !quantum.qubit<3>)
  %r = quantum.reset %lo : !quantum.qubit<2> -> !quantum.qubit<2>
  %m = quantum.merge %r, %hi : (!quantum.qubit<2>, !quantum.qubit<3>) -> !quantum.qubit<5>
  return %m : !quantum.qubit<5>
}

// CHECK-LABEL: func.func @measurement(
// CHECK-SAME: %[[Q:[^:]+]]: !quantum.qubit<2>) {
// CHECK-NEXT: %[[M:.*]], %[[R:.*]] = quantum.measure %[[Q]] : (!quantum.qubit<2>) -> (!quantum.measurement<2>, !quantum.qubit<2>)
// CHECK-NEXT: quantum.deallocate %[[R]] : !quantum.qubit<2>
func.func @measurement(%q: !quantum.qubit<2>) {
  %m, %r = quantum.measure %q : (!quantum.qubit<2>) -> (!quantum.measurement<2>, !quantum.qubit<2>)
  quantum.deallocate %r : !quantum.qubit<2>
  return
}

// CHECK-LABEL: quantum.gate @foo(
// CHECK-SAME: %[[ANGLE:[^:]+]]: f64 {quantum.tag = "angle"}, %[[Q:[^:]+]]: !quantum.qubit<1>) -> !quantum.qubit<1> attributes {note = "keep"} {
// CHECK-NEXT: %[[R:.*]] = quantum.Rz(%[[ANGLE]]) %[[Q]] : !quantum.qubit<1>
// CHECK-NEXT: quantum.return %[[R]] : !quantum.qubit<1>
quantum.gate @foo(%angle: f64 {quantum.tag = "angle"}, %q: !quantum.qubit<1>) -> !quantum.qubit<1> attributes {note = "keep"} {
  %r = quantum.Rz(%angle) %q : !quantum.qubit<1>
  quantum.return %r : !quantum.qubit<1>
}

// CHECK-LABEL: func.func @caller(
// CHECK-SAME: %[[ANGLE:[^:]+]]: f64, %[[Q:[^:]+]]: !quantum.qubit<1>) -> !quantum.qubit<1> {
// CHECK-NEXT: %[[R:.*]] = quantum.call @foo(%[[ANGLE]], %[[Q]]) {note = "keep"} : (f64, !quantum.qubit<1>) -> !quantum.qubit<1>
func.func @caller(%angle: f64, %q: !quantum.qubit<1>) -> !quantum.qubit<1> {
  %r = quantum.call @foo(%angle, %q) {note = "keep"} : (f64, !quantum.qubit<1>) -> !quantum.qubit<1>
  return %r : !quantum.qubit<1>
}

// CHECK-LABEL: quantum.gate @empty() {
// CHECK-NEXT: quantum.return
quantum.gate @empty() {
  quantum.return
}

// CHECK-LABEL: func.func @empty_call() {
// CHECK-NEXT: quantum.call @empty() : () -> ()
func.func @empty_call() {
  quantum.call @empty() : () -> ()
  return
}

// CHECK-LABEL: func.func @controlled(
// CHECK-SAME: %[[C:[^:]+]]: !quantum.qubit<1>, %[[Q:[^:]+]]: !quantum.qubit<2>) -> (!quantum.qubit<1>, !quantum.qubit<2>) {
// CHECK-NEXT: %[[R:.*]]:2 = quantum.ctrl (%[[C]], %[[Q]]) : (!quantum.qubit<1>, !quantum.qubit<2>) -> (!quantum.qubit<1>, !quantum.qubit<2>) {
// CHECK-NEXT: ^bb0(%[[ARG:[^:]+]]: !quantum.qubit<2>):
// CHECK-NEXT: %[[B:.*]] = quantum.barrier (%[[ARG]]) : (!quantum.qubit<2>) -> !quantum.qubit<2>
// CHECK-NEXT: quantum.yield %[[B]] : !quantum.qubit<2>
func.func @controlled(%c: !quantum.qubit<1>, %q: !quantum.qubit<2>) -> (!quantum.qubit<1>, !quantum.qubit<2>) {
  %r:2 = quantum.ctrl (%c, %q) : (!quantum.qubit<1>, !quantum.qubit<2>) -> (!quantum.qubit<1>, !quantum.qubit<2>) {
  ^bb0(%arg: !quantum.qubit<2>):
    %b = quantum.barrier (%arg) : (!quantum.qubit<2>) -> !quantum.qubit<2>
    quantum.yield %b : !quantum.qubit<2>
  }
  return %r#0, %r#1 : !quantum.qubit<1>, !quantum.qubit<2>
}

// CHECK-LABEL: quantum.gate @external(!quantum.qubit<1>) -> !quantum.qubit<1>
quantum.gate @external(!quantum.qubit<1>) -> !quantum.qubit<1>

// CHECK-LABEL: func.func @multiple_controls(
// CHECK-SAME: %[[C0:[^:]+]]: !quantum.qubit<1>, %[[C1:[^:]+]]: !quantum.qubit<1>, %[[Q:[^:]+]]: !quantum.qubit<2>)
// CHECK-NEXT: %[[R:.*]]:3 = quantum.ctrl (%[[C0]], %[[C1]], %[[Q]]) {nctrls = 2 : index} : (!quantum.qubit<1>, !quantum.qubit<1>, !quantum.qubit<2>) -> (!quantum.qubit<1>, !quantum.qubit<1>, !quantum.qubit<2>) {
// CHECK-NEXT: ^bb0(%[[ARG:[^:]+]]: !quantum.qubit<2>):
// CHECK-NEXT: quantum.yield %[[ARG]] : !quantum.qubit<2>
func.func @multiple_controls(%c0: !quantum.qubit<1>, %c1: !quantum.qubit<1>, %q: !quantum.qubit<2>) -> (!quantum.qubit<1>, !quantum.qubit<1>, !quantum.qubit<2>) {
  %r:3 = quantum.ctrl (%c0, %c1, %q) {nctrls = 2 : index} : (!quantum.qubit<1>, !quantum.qubit<1>, !quantum.qubit<2>) -> (!quantum.qubit<1>, !quantum.qubit<1>, !quantum.qubit<2>) {
  ^bb0(%arg: !quantum.qubit<2>):
    quantum.yield %arg : !quantum.qubit<2>
  }
  return %r#0, %r#1, %r#2 : !quantum.qubit<1>, !quantum.qubit<1>, !quantum.qubit<2>
}

// CHECK-LABEL: func.func @no_targets(
// CHECK-SAME: %[[C:[^:]+]]: !quantum.qubit<1>) -> !quantum.qubit<1> {
// CHECK-NEXT: %[[R:.*]] = quantum.ctrl (%[[C]]) : (!quantum.qubit<1>) -> !quantum.qubit<1> {
// CHECK-NEXT: quantum.yield
func.func @no_targets(%c: !quantum.qubit<1>) -> !quantum.qubit<1> {
  %r = quantum.ctrl (%c) : (!quantum.qubit<1>) -> !quantum.qubit<1> {
    quantum.yield
  }
  return %r : !quantum.qubit<1>
}

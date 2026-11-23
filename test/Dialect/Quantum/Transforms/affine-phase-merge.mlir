// RUN: quantum-opt --quantum-affine-phase-merge --quantum-verify-linearity --split-input-file %s | FileCheck %s

// Native diagonals stay native while the register-wide Rz gates merge.
module {
  qpu.module @test {
    // CHECK-LABEL: sym_name = "native_gates"
    "qpu.circuit"() <{sym_name = "native_gates", function_type = (!quantum.qubit<2>, f64) -> (!quantum.qubit<2>)}> ({
      // CHECK: ^bb0(%[[Q:.*]]: !quantum.qubit<2>, %[[THETA:.*]]: f64):
    ^bb0(%q: !quantum.qubit<2>, %theta: f64):
      // CHECK: %[[SUM:.*]] = arith.addf %[[THETA]], %[[THETA]] : f64
      // CHECK-NEXT: %[[RZ:.*]] = "quantum.Rz"(%[[Q]], %[[SUM]])
      %r0 = "quantum.Rz"(%q, %theta) : (!quantum.qubit<2>, f64) -> !quantum.qubit<2>
      // CHECK: %[[T:.*]] = "quantum.T"(%[[RZ]])
      %t = "quantum.T"(%r0) : (!quantum.qubit<2>) -> !quantum.qubit<2>
      // CHECK: %[[TD:.*]] = "quantum.Tdg"(%[[T]])
      %td = "quantum.Tdg"(%t) : (!quantum.qubit<2>) -> !quantum.qubit<2>
      // CHECK: %[[S:.*]] = "quantum.S"(%[[TD]])
      %s = "quantum.S"(%td) : (!quantum.qubit<2>) -> !quantum.qubit<2>
      // CHECK-NOT: "quantum.Rz"
      %r1 = "quantum.Rz"(%s, %theta) : (!quantum.qubit<2>, f64) -> !quantum.qubit<2>
      // CHECK: "qpu.return"(%[[S]])
      "qpu.return"(%r1) : (!quantum.qubit<2>) -> ()
    }) : () -> ()
  }
}

// -----

// Three CNOTs exchange the wires; the rotations still have the same predicate.
module {
  qpu.module @test {
    // CHECK-LABEL: sym_name = "three_cnot_exchange"
    "qpu.circuit"() <{sym_name = "three_cnot_exchange", function_type = (!quantum.qubit<1>, !quantum.qubit<1>, f64) -> (!quantum.qubit<1>, !quantum.qubit<1>)}> ({
      // CHECK: ^bb0(%{{.*}}: !quantum.qubit<1>, %[[B:.*]]: !quantum.qubit<1>, %[[ANGLE:.*]]: f64):
    ^bb0(%a: !quantum.qubit<1>, %b: !quantum.qubit<1>, %theta: f64):
      // CHECK: %[[TOTAL:.*]] = arith.addf %[[ANGLE]], %[[ANGLE]] : f64
      // CHECK-NEXT: %{{.*}} = "quantum.Rz"(%[[B]], %[[TOTAL]])
      %phase = "quantum.Rz"(%b, %theta) : (!quantum.qubit<1>, f64) -> !quantum.qubit<1>
      %a1, %b1 = "quantum.CNOT"(%a, %phase) : (!quantum.qubit<1>, !quantum.qubit<1>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
      %b2, %a2 = "quantum.CNOT"(%b1, %a1) : (!quantum.qubit<1>, !quantum.qubit<1>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
      %a3, %b3 = "quantum.CNOT"(%a2, %b2) : (!quantum.qubit<1>, !quantum.qubit<1>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
      // CHECK-NOT: "quantum.Rz"
      %after = "quantum.Rz"(%a3, %theta) : (!quantum.qubit<1>, f64) -> !quantum.qubit<1>
      // CHECK: "qpu.return"
      "qpu.return"(%after, %b3) : (!quantum.qubit<1>, !quantum.qubit<1>) -> ()
    }) : () -> ()
  }
}

// -----

// A late angle cannot move to the first rotation, but later rotations can merge.
module {
  qpu.module @test {
    // CHECK-LABEL: sym_name = "late_angle"
    "qpu.circuit"() <{sym_name = "late_angle", function_type = (!quantum.qubit<1>, f64, f64) -> (!quantum.qubit<1>)}> ({
      // CHECK: ^bb0(%[[Q:.*]]: !quantum.qubit<1>, %[[A:.*]]: f64, %[[B:.*]]: f64):
    ^bb0(%q: !quantum.qubit<1>, %alpha: f64, %beta: f64):
      // CHECK: %[[FIRST:.*]] = "quantum.Rz"(%[[Q]], %[[A]])
      %r0 = "quantum.Rz"(%q, %alpha) : (!quantum.qubit<1>, f64) -> !quantum.qubit<1>
      // CHECK: %[[LATE:.*]] = arith.addf %[[A]], %[[B]] : f64
      %late = arith.addf %alpha, %beta : f64
      // CHECK: %[[SUM:.*]] = arith.addf %[[LATE]], %[[LATE]] : f64
      // CHECK-NEXT: %[[LAST:.*]] = "quantum.Rz"(%[[FIRST]], %[[SUM]])
      %r1 = "quantum.Rz"(%r0, %late) : (!quantum.qubit<1>, f64) -> !quantum.qubit<1>
      %r2 = "quantum.Rz"(%r1, %late) : (!quantum.qubit<1>, f64) -> !quantum.qubit<1>
      // CHECK-NOT: "quantum.Rz"
      // CHECK: "qpu.return"(%[[LAST]])
      "qpu.return"(%r2) : (!quantum.qubit<1>) -> ()
    }) : () -> ()
  }
}

// -----

// Equality of one lane does not permit merging a whole-register rotation.
module {
  qpu.module @test {
    // CHECK-LABEL: sym_name = "partial_register_match"
    // CHECK-COUNT-2: "quantum.Rz"
    // CHECK-NOT: "quantum.Rz"
    // CHECK: "qpu.return"
    "qpu.circuit"() <{sym_name = "partial_register_match", function_type = (!quantum.qubit<2>, f64) -> (!quantum.qubit<2>)}> ({
    ^bb0(%q: !quantum.qubit<2>, %theta: f64):
      %r0 = "quantum.Rz"(%q, %theta) : (!quantum.qubit<2>, f64) -> !quantum.qubit<2>
      %a, %b = "quantum.split"(%r0) : (!quantum.qubit<2>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
      %x = "quantum.X"(%b) : (!quantum.qubit<1>) -> !quantum.qubit<1>
      %ab = "quantum.merge"(%a, %x) : (!quantum.qubit<1>, !quantum.qubit<1>) -> !quantum.qubit<2>
      %r1 = "quantum.Rz"(%ab, %theta) : (!quantum.qubit<2>, f64) -> !quantum.qubit<2>
      "qpu.return"(%r1) : (!quantum.qubit<2>) -> ()
    }) : () -> ()
  }
}

// -----

// A complement and a fresh H output both change the phase predicate.
module {
  qpu.module @test {
    // CHECK-LABEL: sym_name = "predicate_changes"
    // CHECK-COUNT-3: "quantum.Rz"
    // CHECK-NOT: "quantum.Rz"
    // CHECK: "qpu.return"
    "qpu.circuit"() <{sym_name = "predicate_changes", function_type = (!quantum.qubit<1>, f64) -> (!quantum.qubit<1>)}> ({
    ^bb0(%q: !quantum.qubit<1>, %theta: f64):
      %r0 = "quantum.Rz"(%q, %theta) : (!quantum.qubit<1>, f64) -> !quantum.qubit<1>
      %x = "quantum.X"(%r0) : (!quantum.qubit<1>) -> !quantum.qubit<1>
      %r1 = "quantum.Rz"(%x, %theta) : (!quantum.qubit<1>, f64) -> !quantum.qubit<1>
      %h = "quantum.H"(%r1) : (!quantum.qubit<1>) -> !quantum.qubit<1>
      %r2 = "quantum.Rz"(%h, %theta) : (!quantum.qubit<1>, f64) -> !quantum.qubit<1>
      "qpu.return"(%r2) : (!quantum.qubit<1>) -> ()
    }) : () -> ()
  }
}

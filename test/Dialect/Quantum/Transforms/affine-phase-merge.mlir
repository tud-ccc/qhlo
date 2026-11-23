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

// -----

// Recomputing a parity permits merging rotations separated by CNOTs.
module {
  qpu.module @test [#qpu.target<qubits = 3, coupling = [[0, 1], [1, 2]]>] {
    // CHECK-LABEL: sym_name = "simple_rz_cancelling"
    "qpu.circuit"() <{function_type = (f64, f64, f64, f64) -> (), sym_name = "simple_rz_cancelling"}>({
      // CHECK: ^bb0(%[[T1:.+]]: {{.*}}, %[[T2:.+]]: {{.*}}, %[[T3:.+]]: {{.*}}, %[[T4:.+]]: {{.*}}):
    ^bb0(%theta1: f64, %theta2: f64, %theta3: f64, %theta4: f64):
      // CHECK: %[[X0:.+]] = "quantum.alloc"() : () -> !quantum.qubit<1>
      %x0 = "quantum.alloc"() : () -> (!quantum.qubit<1>)
      // CHECK: %[[Y0:.+]] = "quantum.alloc"() : () -> !quantum.qubit<1>
      %y0 = "quantum.alloc"() : () -> (!quantum.qubit<1>)
      // CHECK: %[[P:.+]] = arith.addf %[[T1]], %[[T4]] : f64
      // CHECK: %[[Y1:.+]] = "quantum.Rz"(%[[Y0]], %[[P]]) : (!quantum.qubit<1>, f64) -> !quantum.qubit<1>
      %y1 = "quantum.Rz"(%y0, %theta1) : (!quantum.qubit<1>, f64) -> (!quantum.qubit<1>)
      // CHECK: %[[X2:.+]], %[[Y2:.+]] = "quantum.CNOT"(%[[X0]], %[[Y1]]) : (!quantum.qubit<1>, !quantum.qubit<1>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
      %x2, %y2 = "quantum.CNOT" (%x0, %y1) : (!quantum.qubit<1>, !quantum.qubit<1>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
      // CHECK: %[[Y3:.+]] = "quantum.Rz"(%[[Y2]], %[[T2]]) : (!quantum.qubit<1>, f64) -> !quantum.qubit<1>
      %y3 = "quantum.Rz"(%y2, %theta2) : (!quantum.qubit<1>, f64) -> (!quantum.qubit<1>)
      // CHECK: %[[X4:.+]], %[[Y4:.+]] = "quantum.CNOT"(%[[X2]], %[[Y3]]) : (!quantum.qubit<1>, !quantum.qubit<1>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
      %x4, %y4 = "quantum.CNOT" (%x2, %y3) : (!quantum.qubit<1>, !quantum.qubit<1>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
      // CHECK: %[[X5:.+]] = "quantum.Rz"(%[[X4]], %[[T3]]) : (!quantum.qubit<1>, f64) -> !quantum.qubit<1>
      %x5 = "quantum.Rz"(%x4, %theta3) : (!quantum.qubit<1>, f64) -> (!quantum.qubit<1>)
      // CHECK-NOT: "quantum.Rz"
      %y5 = "quantum.Rz"(%y4, %theta4) : (!quantum.qubit<1>, f64) -> (!quantum.qubit<1>)
      // CHECK: %[[X6:.+]], %[[Y6:.+]] = "quantum.CNOT"(%[[X5]], %[[Y4]]) : (!quantum.qubit<1>, !quantum.qubit<1>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
      %x6, %y6 = "quantum.CNOT" (%x5, %y5) : (!quantum.qubit<1>, !quantum.qubit<1>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
      // CHECK: "quantum.deallocate"(%[[X6]])
      "quantum.deallocate"(%x6) : (!quantum.qubit<1>) -> ()
      // CHECK: "quantum.deallocate"(%[[Y6]])
      "quantum.deallocate"(%y6) : (!quantum.qubit<1>) -> ()
      "qpu.return"() : () -> ()
    }) : () -> ()
  }
}

// -----

// H on an unrelated wire does not destroy a reusable parity.
module {
  qpu.module @test [#qpu.target<qubits = 3, coupling = [[0, 1], [1, 2]]>] {
    // CHECK-LABEL: sym_name = "rz_with_h_cancelling"
    "qpu.circuit"() <{function_type = (f64, f64, f64, f64) -> (), sym_name = "rz_with_h_cancelling"}>({
      // CHECK: ^bb0(%[[T1:.+]]: {{.*}}, %[[T2:.+]]: {{.*}}, %[[T3:.+]]: {{.*}}, %[[T4:.+]]: {{.*}}):
    ^bb0(%theta1: f64, %theta2: f64, %theta3: f64, %theta4: f64):
      // CHECK: %[[X0:.+]] = "quantum.alloc"() : () -> !quantum.qubit<1>
      %x0 = "quantum.alloc"() : () -> !quantum.qubit<1>
      // CHECK: %[[Y0:.+]] = "quantum.alloc"() : () -> !quantum.qubit<1>
      %y0 = "quantum.alloc"() : () -> !quantum.qubit<1>
      // CHECK: %[[Z0:.+]] = "quantum.alloc"() : () -> !quantum.qubit<1>
      %z0 = "quantum.alloc"() : () -> !quantum.qubit<1>

      // CHECK: %[[X1:.+]] = "quantum.H"(%[[X0]]) : (!quantum.qubit<1>) -> !quantum.qubit<1>
      %x1 = "quantum.H"(%x0) : (!quantum.qubit<1>) -> !quantum.qubit<1>
      // CHECK: %[[Y1:.+]] = "quantum.H"(%[[Y0]]) : (!quantum.qubit<1>) -> !quantum.qubit<1>
      %y1 = "quantum.H"(%y0) : (!quantum.qubit<1>) -> !quantum.qubit<1>
      // CHECK: %[[Z1:.+]] = "quantum.H"(%[[Z0]]) : (!quantum.qubit<1>) -> !quantum.qubit<1>
      %z1 = "quantum.H"(%z0) : (!quantum.qubit<1>) -> !quantum.qubit<1>

      // CHECK: %[[P:.+]] = arith.addf %[[T1]], %[[T4]] : f64
      // CHECK: %[[Y2:.+]] = "quantum.Rz"(%[[Y1]], %[[P]]) : (!quantum.qubit<1>, f64) -> !quantum.qubit<1>
      %y2 = "quantum.Rz"(%y1, %theta1) : (!quantum.qubit<1>, f64) -> !quantum.qubit<1>
      // CHECK: %[[Z2:.+]] = "quantum.Rz"(%[[Z1]], %[[T2]]) : (!quantum.qubit<1>, f64) -> !quantum.qubit<1>
      %z2 = "quantum.Rz"(%z1, %theta2) : (!quantum.qubit<1>, f64) -> !quantum.qubit<1>

      // CHECK: %[[Y3:.+]], %[[X3:.+]] = "quantum.CNOT"(%[[Y2]], %[[X1]]) : (!quantum.qubit<1>, !quantum.qubit<1>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
      %y3, %x3 = "quantum.CNOT"(%y2, %x1) : (!quantum.qubit<1>, !quantum.qubit<1>) -> (!quantum.qubit<1>, !quantum.qubit<1>)

      // CHECK: %[[X4:.+]] = "quantum.Rz"(%[[X3]], %[[T3]]) : (!quantum.qubit<1>, f64) -> !quantum.qubit<1>
      %x4 = "quantum.Rz"(%x3, %theta3) : (!quantum.qubit<1>, f64) -> !quantum.qubit<1>
      // CHECK: %[[Y4:.+]], %[[Z4:.+]] = "quantum.CNOT"(%[[Y3]], %[[Z2]]) : (!quantum.qubit<1>, !quantum.qubit<1>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
      %y4, %z4 = "quantum.CNOT"(%y3, %z2) : (!quantum.qubit<1>, !quantum.qubit<1>) -> (!quantum.qubit<1>, !quantum.qubit<1>)

      // CHECK: %[[X5:.+]], %[[Y5:.+]] = "quantum.CNOT"(%[[X4]], %[[Y4]]) : (!quantum.qubit<1>, !quantum.qubit<1>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
      %x5, %y5 = "quantum.CNOT"(%x4, %y4) : (!quantum.qubit<1>, !quantum.qubit<1>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
      // CHECK: %[[Z5:.+]] = "quantum.H"(%[[Z4]]) : (!quantum.qubit<1>) -> !quantum.qubit<1>
      %z5 = "quantum.H"(%z4) : (!quantum.qubit<1>) -> !quantum.qubit<1>

      // CHECK: %[[Y6:.+]], %[[Z6:.+]] = "quantum.CNOT"(%[[Y5]], %[[Z5]]) : (!quantum.qubit<1>, !quantum.qubit<1>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
      %y6, %z6 = "quantum.CNOT"(%y5, %z5) : (!quantum.qubit<1>, !quantum.qubit<1>) -> (!quantum.qubit<1>, !quantum.qubit<1>)

      // CHECK: %[[X7:.+]], %[[Y7:.+]] = "quantum.CNOT"(%[[X5]], %[[Y6]]) : (!quantum.qubit<1>, !quantum.qubit<1>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
      %x7, %y7 = "quantum.CNOT"(%x5, %y6) : (!quantum.qubit<1>, !quantum.qubit<1>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
      // CHECK-NOT: "quantum.Rz"
      %y8 = "quantum.Rz"(%y7, %theta4) : (!quantum.qubit<1>, f64) -> !quantum.qubit<1>

      // CHECK: %[[X9:.+]] = "quantum.H"(%[[X7]]) : (!quantum.qubit<1>) -> !quantum.qubit<1>
      %x9 = "quantum.H"(%x7) : (!quantum.qubit<1>) -> !quantum.qubit<1>
      // CHECK: %[[Y9:.+]] = "quantum.H"(%[[Y7]]) : (!quantum.qubit<1>) -> !quantum.qubit<1>
      %y9 = "quantum.H"(%y8) : (!quantum.qubit<1>) -> !quantum.qubit<1>

      // CHECK: "quantum.deallocate"(%[[X9]])
      "quantum.deallocate"(%x9) : (!quantum.qubit<1>) -> ()
      // CHECK: "quantum.deallocate"(%[[Y9]])
      "quantum.deallocate"(%y9) : (!quantum.qubit<1>) -> ()
      // CHECK: "quantum.deallocate"(%[[Z6]])
      "quantum.deallocate"(%z6) : (!quantum.qubit<1>) -> ()
      "qpu.return"() : () -> ()
    }) : () -> ()
  }
}

// -----

// The same parity can move between different physical wires.
module {
  qpu.module @test [#qpu.target<qubits = 3, coupling = [[0, 1], [1, 2]]>] {
    // CHECK-LABEL: sym_name = "rz_diff_wires_cancelling"
    "qpu.circuit"() <{function_type = (f64, f64) -> (), sym_name = "rz_diff_wires_cancelling"}>({
      // CHECK: ^bb0(%[[T1:.+]]: {{.*}}, %[[T2:.+]]: {{.*}}):
    ^bb0(%theta1: f64, %theta2: f64):

      // CHECK: %[[X0:.+]] = "quantum.alloc"() : () -> !quantum.qubit<1>
      %x0 = "quantum.alloc"() : () -> !quantum.qubit<1>
      // CHECK: %[[Y0:.+]] = "quantum.alloc"() : () -> !quantum.qubit<1>
      %y0 = "quantum.alloc"() : () -> !quantum.qubit<1>

      // CHECK: %[[X1:.+]], %[[Y1:.+]] = "quantum.CNOT"(%[[X0]], %[[Y0]]) : (!quantum.qubit<1>, !quantum.qubit<1>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
      %x1, %y1 = "quantum.CNOT"(%x0, %y0) : (!quantum.qubit<1>, !quantum.qubit<1>) -> (!quantum.qubit<1>, !quantum.qubit<1>)

      // CHECK: %[[P:.+]] = arith.addf %[[T1]], %[[T2]] : f64
      // CHECK: %[[Y2:.+]] = "quantum.Rz"(%[[Y1]], %[[P]]) : (!quantum.qubit<1>, f64) -> !quantum.qubit<1>
      %y2 = "quantum.Rz"(%y1, %theta1) : (!quantum.qubit<1>, f64) -> !quantum.qubit<1>

      // CHECK: %[[X3:.+]], %[[Y3:.+]] = "quantum.CNOT"(%[[X1]], %[[Y2]]) : (!quantum.qubit<1>, !quantum.qubit<1>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
      %x3, %y3 = "quantum.CNOT"(%x1, %y2) : (!quantum.qubit<1>, !quantum.qubit<1>) -> (!quantum.qubit<1>, !quantum.qubit<1>)

      // CHECK: %[[Y4:.+]], %[[X4:.+]] = "quantum.CNOT"(%[[Y3]], %[[X3]]) : (!quantum.qubit<1>, !quantum.qubit<1>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
      %y4, %x4 = "quantum.CNOT"(%y3, %x3) : (!quantum.qubit<1>, !quantum.qubit<1>) -> (!quantum.qubit<1>, !quantum.qubit<1>)

      // CHECK-NOT: "quantum.Rz"
      %x5 = "quantum.Rz"(%x4, %theta2) : (!quantum.qubit<1>, f64) -> !quantum.qubit<1>

      // CHECK: %[[Y6:.+]], %[[X6:.+]] = "quantum.CNOT"(%[[Y4]], %[[X4]]) : (!quantum.qubit<1>, !quantum.qubit<1>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
      %y6, %x6 = "quantum.CNOT"(%y4, %x5) : (!quantum.qubit<1>, !quantum.qubit<1>) -> (!quantum.qubit<1>, !quantum.qubit<1>)

      // CHECK: "quantum.deallocate"(%[[X6]])
      "quantum.deallocate"(%x6) : (!quantum.qubit<1>) -> ()
      // CHECK: "quantum.deallocate"(%[[Y6]])
      "quantum.deallocate"(%y6) : (!quantum.qubit<1>) -> ()

      "qpu.return" () : () -> ()
    }) : () -> ()
  }
}

// -----

// Rotations merge on each side of H, but never across it.
module {
  qpu.module @test [#qpu.target<qubits = 3, coupling = [[0, 1], [1, 2]]>] {
    // CHECK-LABEL: sym_name = "merge_rz_diff_h"
    "qpu.circuit"() <{function_type = (f64, f64, f64, f64) -> (), sym_name = "merge_rz_diff_h"}>({
      // CHECK: ^bb0(%[[T1:.+]]: {{.*}}, %[[T2:.+]]: {{.*}}, %[[T3:.+]]: {{.*}}, %[[T4:.+]]: {{.*}}):
    ^bb0(%theta1: f64, %theta2: f64, %theta3: f64, %theta4: f64):

      // CHECK: %[[X0:.+]] = "quantum.alloc"() : () -> !quantum.qubit<1>
      %x0 = "quantum.alloc"() : () -> !quantum.qubit<1>
      // CHECK: %[[X1:.+]] = "quantum.H"(%[[X0]]) : (!quantum.qubit<1>) -> !quantum.qubit<1>
      %x1 = "quantum.H"(%x0) : (!quantum.qubit<1>) -> !quantum.qubit<1>
      // CHECK: %[[P1:.+]] = arith.addf %[[T1]], %[[T2]] : f64
      // CHECK: %[[X2:.+]] = "quantum.Rz"(%[[X1]], %[[P1]]) : (!quantum.qubit<1>, f64) -> !quantum.qubit<1>
      %x2 = "quantum.Rz"(%x1, %theta1) : (!quantum.qubit<1>, f64) -> !quantum.qubit<1>
      // CHECK-NOT: "quantum.Rz"
      %x3 = "quantum.Rz"(%x2, %theta2) : (!quantum.qubit<1>, f64) -> !quantum.qubit<1>
      // CHECK: %[[X3:.+]] = "quantum.H"(%[[X2]]) : (!quantum.qubit<1>) -> !quantum.qubit<1>
      %x4 = "quantum.H"(%x3) : (!quantum.qubit<1>) -> !quantum.qubit<1>
      // CHECK: %[[P2:.+]] = arith.addf %[[T3]], %[[T4]] : f64
      // CHECK: %[[X4:.+]] = "quantum.Rz"(%[[X3]], %[[P2]]) : (!quantum.qubit<1>, f64) -> !quantum.qubit<1>
      %x5 = "quantum.Rz"(%x4, %theta3) : (!quantum.qubit<1>, f64) -> !quantum.qubit<1>
      // CHECK-NOT: "quantum.Rz"
      %x6 = "quantum.Rz"(%x5, %theta4) : (!quantum.qubit<1>, f64) -> !quantum.qubit<1>
      // CHECK: "quantum.deallocate"(%[[X4]])
      "quantum.deallocate"(%x6) : (!quantum.qubit<1>) -> ()

      "qpu.return" () : () -> ()
    }) : () -> ()
  }
}

// -----

// Native SWAP preserves the exchanged affine predicates.
module {
  qpu.module @test [#qpu.target<qubits = 3, coupling = [[0, 1], [1, 2]]>] {
    // CHECK-LABEL: sym_name = "swap_rz"
    "qpu.circuit"() <{function_type = (f64, f64) -> (), sym_name = "swap_rz"}>({
      // CHECK: ^bb0(%[[T1:.+]]: {{.*}}, %[[T2:.+]]: {{.*}}):
    ^bb0(%theta1: f64, %theta2: f64):
      // CHECK: %[[X0:.+]] = "quantum.alloc"() : () -> !quantum.qubit<1>
      %x0 = "quantum.alloc"() : () -> !quantum.qubit<1>
      // CHECK: %[[Y0:.+]] = "quantum.alloc"() : () -> !quantum.qubit<1>
      %y0 = "quantum.alloc"() : () -> !quantum.qubit<1>
      // CHECK: %[[X1:.+]], %[[Y1:.+]] = "quantum.CNOT"(%[[X0]], %[[Y0]]) : (!quantum.qubit<1>, !quantum.qubit<1>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
      %x1, %y1 = "quantum.CNOT"(%x0, %y0) : (!quantum.qubit<1>, !quantum.qubit<1>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
      // CHECK: %[[P:.+]] = arith.addf %[[T1]], %[[T2]] : f64
      // CHECK: %[[Y2:.+]] = "quantum.Rz"(%[[Y1]], %[[P]]) : (!quantum.qubit<1>, f64) -> !quantum.qubit<1>
      %y2 = "quantum.Rz"(%y1, %theta1) : (!quantum.qubit<1>, f64) -> !quantum.qubit<1>
      // CHECK: %[[X3:.+]], %[[Y3:.+]] = "quantum.CNOT"(%[[X1]], %[[Y2]]) : (!quantum.qubit<1>, !quantum.qubit<1>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
      %x3, %y3 = "quantum.CNOT"(%x1, %y2) : (!quantum.qubit<1>, !quantum.qubit<1>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
      // CHECK: %[[X4:.+]], %[[Y4:.+]] = "quantum.SWAP"(%[[X3]], %[[Y3]]) : (!quantum.qubit<1>, !quantum.qubit<1>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
      %x4, %y4 = "quantum.SWAP"(%x3, %y3) : (!quantum.qubit<1>, !quantum.qubit<1>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
      // CHECK: %[[X5:.+]], %[[Y5:.+]] = "quantum.CNOT"(%[[X4]], %[[Y4]]) : (!quantum.qubit<1>, !quantum.qubit<1>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
      %x5, %y5 = "quantum.CNOT"(%x4, %y4) : (!quantum.qubit<1>, !quantum.qubit<1>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
      // CHECK-NOT: "quantum.Rz"
      %y6 = "quantum.Rz"(%y5, %theta2) : (!quantum.qubit<1>, f64) -> !quantum.qubit<1>
      // CHECK: %[[X6:.+]], %[[Y6:.+]] = "quantum.CNOT"(%[[X5]], %[[Y5]]) : (!quantum.qubit<1>, !quantum.qubit<1>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
      %x7, %y7 = "quantum.CNOT"(%x5, %y6) : (!quantum.qubit<1>, !quantum.qubit<1>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
      // CHECK: "quantum.deallocate"(%[[X6]])
      "quantum.deallocate"(%x7) : (!quantum.qubit<1>) -> ()
      // CHECK: "quantum.deallocate"(%[[Y6]])
      "quantum.deallocate"(%y7) : (!quantum.qubit<1>) -> ()

      "qpu.return" () : () -> ()
    }) : () -> ()
  }
}

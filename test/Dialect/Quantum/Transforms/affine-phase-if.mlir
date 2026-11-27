// RUN: quantum-opt --quantum-affine-phase-merge --quantum-verify-linearity --split-input-file %s | FileCheck %s

// Exclusive arms may consume the same captures.
// CHECK-LABEL: sym_name = "captured_tuple"
// CHECK: ^bb0(%[[COND:.*]]: i1, %[[A:.*]]: !quantum.qubit<1>, %[[THETA:.*]]: f64, %[[B:.*]]: !quantum.qubit<1>):
// CHECK-NEXT: %[[RESULT:.*]]:3 = scf.if %[[COND]] -> (!quantum.qubit<1>, f64, !quantum.qubit<1>) {
// CHECK-NEXT: %[[THEN:.*]] = "quantum.X"(%[[A]])
// CHECK-NEXT: scf.yield %[[THEN]], %[[THETA]], %[[B]] : !quantum.qubit<1>, f64, !quantum.qubit<1>
// CHECK-NEXT: } else {
// CHECK-NEXT: %[[ELSE:.*]] = "quantum.X"(%[[A]])
// CHECK-NEXT: scf.yield %[[B]], %[[THETA]], %[[ELSE]] : !quantum.qubit<1>, f64, !quantum.qubit<1>
// CHECK-NEXT: }
// CHECK-NEXT: "qpu.return"(%[[RESULT]]#0, %[[RESULT]]#1, %[[RESULT]]#2)
module {
  qpu.module @test {
    "qpu.circuit"() <{sym_name = "captured_tuple", function_type = (i1, !quantum.qubit<1>, f64, !quantum.qubit<1>) -> (!quantum.qubit<1>, f64, !quantum.qubit<1>)}> ({
    ^bb0(%cond: i1, %a: !quantum.qubit<1>, %theta: f64, %b: !quantum.qubit<1>):
      %r:3 = scf.if %cond -> (!quantum.qubit<1>, f64, !quantum.qubit<1>) {
        %x = "quantum.X"(%a) : (!quantum.qubit<1>) -> !quantum.qubit<1>
        scf.yield %x, %theta, %b : !quantum.qubit<1>, f64, !quantum.qubit<1>
      } else {
        %x = "quantum.X"(%a) : (!quantum.qubit<1>) -> !quantum.qubit<1>
        scf.yield %b, %theta, %x : !quantum.qubit<1>, f64, !quantum.qubit<1>
      }
      "qpu.return"(%r#0, %r#1, %r#2) : (!quantum.qubit<1>, f64, !quantum.qubit<1>) -> ()
    }) : () -> ()
  }
}

// -----

// A result-free if has a direct parent edge when the else region is absent.
// CHECK-LABEL: sym_name = "no_else"
// CHECK: ^bb0(%[[COND:.*]]: i1, %[[THETA:.*]]: f64):
// CHECK-NEXT: scf.if %[[COND]] {
// CHECK-NEXT: %{{.*}} = arith.addf %[[THETA]], %[[THETA]] : f64
// CHECK-NEXT: }
// CHECK-NEXT: "qpu.return"() : () -> ()
module {
  qpu.module @test {
    "qpu.circuit"() <{sym_name = "no_else", function_type = (i1, f64) -> ()}> ({
    ^bb0(%cond: i1, %theta: f64):
      scf.if %cond {
        %sum = arith.addf %theta, %theta : f64
        scf.yield
      }
      "qpu.return"() : () -> ()
    }) : () -> ()
  }
}

// -----

// Merge outer phases across the if, keeping each arm-local group separate.
// CHECK-LABEL: sym_name = "branch_phases"
// CHECK: ^bb0(%[[COND:.*]]: i1, %[[Q:.*]]: !quantum.qubit<1>, %[[THETA:.*]]: f64):
// CHECK-NEXT: %[[SUM:.*]] = arith.addf %[[THETA]], %[[THETA]] : f64
// CHECK-NEXT: %[[TOTAL:.*]] = arith.addf %[[SUM]], %[[THETA]] : f64
// CHECK-NEXT: %[[BEFORE:.*]] = "quantum.Rz"(%[[Q]], %[[TOTAL]])
// CHECK-NEXT: %[[OUT:.*]] = scf.if %[[COND]] -> (!quantum.qubit<1>) {
// CHECK-NEXT: %[[THEN_ANGLE:.*]] = arith.addf %[[THETA]], %[[THETA]] : f64
// CHECK-NEXT: %[[THEN_SUM:.*]] = arith.addf %[[THEN_ANGLE]], %[[THEN_ANGLE]] : f64
// CHECK-NEXT: %[[THEN_RZ:.*]] = "quantum.Rz"(%[[BEFORE]], %[[THEN_SUM]])
// CHECK-NEXT: scf.yield %[[THEN_RZ]] : !quantum.qubit<1>
// CHECK-NEXT: } else {
// CHECK-NEXT: %[[ELSE_ANGLE:.*]] = arith.subf %[[THETA]], %[[THETA]] : f64
// CHECK-NEXT: %[[ELSE_SUM:.*]] = arith.addf %[[ELSE_ANGLE]], %[[ELSE_ANGLE]] : f64
// CHECK-NEXT: %[[ELSE_RZ:.*]] = "quantum.Rz"(%[[BEFORE]], %[[ELSE_SUM]])
// CHECK-NEXT: scf.yield %[[ELSE_RZ]] : !quantum.qubit<1>
// CHECK-NEXT: }
// CHECK-NEXT: "qpu.return"(%[[OUT]])
module {
  qpu.module @test {
    "qpu.circuit"() <{sym_name = "branch_phases", function_type = (i1, !quantum.qubit<1>, f64) -> (!quantum.qubit<1>)}> ({
    ^bb0(%cond: i1, %q: !quantum.qubit<1>, %theta: f64):
      %before = "quantum.Rz"(%q, %theta) : (!quantum.qubit<1>, f64) -> !quantum.qubit<1>
      %out = scf.if %cond -> (!quantum.qubit<1>) {
        %angle = arith.addf %theta, %theta : f64
        %a = "quantum.Rz"(%before, %angle) : (!quantum.qubit<1>, f64) -> !quantum.qubit<1>
        %b = "quantum.Rz"(%a, %angle) : (!quantum.qubit<1>, f64) -> !quantum.qubit<1>
        scf.yield %b : !quantum.qubit<1>
      } else {
        %angle = arith.subf %theta, %theta : f64
        %a = "quantum.Rz"(%before, %angle) : (!quantum.qubit<1>, f64) -> !quantum.qubit<1>
        %b = "quantum.Rz"(%a, %angle) : (!quantum.qubit<1>, f64) -> !quantum.qubit<1>
        scf.yield %b : !quantum.qubit<1>
      }
      %after = "quantum.Rz"(%out, %theta) : (!quantum.qubit<1>, f64) -> !quantum.qubit<1>
      %last = "quantum.Rz"(%after, %theta) : (!quantum.qubit<1>, f64) -> !quantum.qubit<1>
      "qpu.return"(%last) : (!quantum.qubit<1>) -> ()
    }) : () -> ()
  }
}

// -----

// Identity and SWAP preserve the joint parity a XOR b, while individual output
// parities differ between paths. The CNOT after the join exposes that invariant
// on its target output.
// CHECK-LABEL: sym_name = "identity_or_swap"
// CHECK: ^bb0(%[[COND:.*]]: i1):
// CHECK-NEXT: %[[A:.*]] = "quantum.alloc"()
// CHECK-NEXT: %[[B:.*]] = "quantum.alloc"()
// CHECK-NEXT: %[[OUT:.*]]:2 = scf.if %[[COND]] -> (!quantum.qubit<1>, !quantum.qubit<1>) {
// CHECK-NEXT: scf.yield %[[A]], %[[B]]
// CHECK-NEXT: } else {
// CHECK-NEXT: %[[SA:.*]], %[[SB:.*]] = "quantum.SWAP"(%[[A]], %[[B]])
// CHECK-NEXT: scf.yield %[[SA]], %[[SB]]
// CHECK-NEXT: }
// CHECK-NEXT: %[[CONTROL:.*]], %[[PARITY:.*]] = "quantum.CNOT"(%[[OUT]]#0, %[[OUT]]#1)
// CHECK-NEXT: "quantum.deallocate"(%[[CONTROL]])
// CHECK-NEXT: "quantum.deallocate"(%[[PARITY]])
// CHECK-NEXT: "qpu.return"()
module {
  qpu.module @test {
    "qpu.circuit"() <{function_type = (i1) -> (), sym_name = "identity_or_swap"}> ({
    ^bb0(%cond: i1):
      %a = "quantum.alloc"() : () -> !quantum.qubit<1>
      %b = "quantum.alloc"() : () -> !quantum.qubit<1>

      %out:2 = scf.if %cond -> (!quantum.qubit<1>, !quantum.qubit<1>) {
        scf.yield %a, %b : !quantum.qubit<1>, !quantum.qubit<1>
      } else {
        %sa, %sb = "quantum.SWAP"(%a, %b) : (!quantum.qubit<1>, !quantum.qubit<1>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
        scf.yield %sa, %sb : !quantum.qubit<1>, !quantum.qubit<1>
      }

      %control, %parity = "quantum.CNOT"(%out#0, %out#1) : (!quantum.qubit<1>, !quantum.qubit<1>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
      "quantum.deallocate"(%control) : (!quantum.qubit<1>) -> ()
      "quantum.deallocate"(%parity) : (!quantum.qubit<1>) -> ()
      "qpu.return"() : () -> ()
    }) : () -> ()
  }
}

// -----

// Nested arms retain register lane order and interleaved classical results.
// CHECK-LABEL: sym_name = "captured_register"
// CHECK: ^bb0(%[[COND:.*]]: i1, %[[Q:.*]]: !quantum.qubit<2>, %[[THETA:.*]]: f64):
// CHECK-NEXT: %[[OUT:.*]]:3 = scf.if %[[COND]] -> (!quantum.qubit<1>, f64, !quantum.qubit<1>) {
// CHECK-NEXT: %[[NESTED:.*]]:2 = scf.if %[[COND]] -> (!quantum.qubit<1>, !quantum.qubit<1>) {
// CHECK-NEXT: %[[THEN:.*]]:2 = "quantum.split"(%[[Q]])
// CHECK-NEXT: scf.yield %[[THEN]]#0, %[[THEN]]#1
// CHECK-NEXT: } else {
// CHECK-NEXT: %[[INNER_ELSE:.*]]:2 = "quantum.split"(%[[Q]])
// CHECK-NEXT: scf.yield %[[INNER_ELSE]]#1, %[[INNER_ELSE]]#0
// CHECK-NEXT: }
// CHECK-NEXT: scf.yield %[[NESTED]]#0, %[[THETA]], %[[NESTED]]#1
// CHECK-NEXT: } else {
// CHECK-NEXT: %[[ELSE:.*]]:2 = "quantum.split"(%[[Q]])
// CHECK-NEXT: scf.yield %[[ELSE]]#1, %[[THETA]], %[[ELSE]]#0
// CHECK-NEXT: }
// CHECK-NEXT: %[[MERGED:.*]] = "quantum.merge"(%[[OUT]]#0, %[[OUT]]#2)
// CHECK-NEXT: "qpu.return"(%[[MERGED]], %[[OUT]]#1)
module {
  qpu.module @test {
    "qpu.circuit"() <{sym_name = "captured_register", function_type = (i1, !quantum.qubit<2>, f64) -> (!quantum.qubit<2>, f64)}> ({
    ^bb0(%cond: i1, %q: !quantum.qubit<2>, %theta: f64):
      %out:3 = scf.if %cond -> (!quantum.qubit<1>, f64, !quantum.qubit<1>) {
        %nested:2 = scf.if %cond -> (!quantum.qubit<1>, !quantum.qubit<1>) {
          %a, %b = "quantum.split"(%q) : (!quantum.qubit<2>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
          scf.yield %a, %b : !quantum.qubit<1>, !quantum.qubit<1>
        } else {
          %a, %b = "quantum.split"(%q) : (!quantum.qubit<2>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
          scf.yield %b, %a : !quantum.qubit<1>, !quantum.qubit<1>
        }
        scf.yield %nested#0, %theta, %nested#1 : !quantum.qubit<1>, f64, !quantum.qubit<1>
      } else {
        %a, %b = "quantum.split"(%q) : (!quantum.qubit<2>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
        scf.yield %b, %theta, %a : !quantum.qubit<1>, f64, !quantum.qubit<1>
      }
      %merged = "quantum.merge"(%out#0, %out#2) : (!quantum.qubit<1>, !quantum.qubit<1>) -> !quantum.qubit<2>
      "qpu.return"(%merged, %out#1) : (!quantum.qubit<2>, f64) -> ()
    }) : () -> ()
  }
}

// -----

// A false guard takes the bypass edge and analysis resumes after the if.
// CHECK-LABEL: sym_name = "false_bypass"
// CHECK: ^bb0(%[[Q:.*]]: !quantum.qubit<1>, %[[THETA:.*]]: f64):
// CHECK-NEXT: %[[FALSE:.*]] = arith.constant false
// CHECK-NEXT: scf.if %[[FALSE]] {
// CHECK-NEXT: %{{.*}} = arith.addf %[[THETA]], %[[THETA]] : f64
// CHECK-NEXT: }
// CHECK-NEXT: %[[ANGLE:.*]] = arith.addf %[[THETA]], %[[THETA]] : f64
// CHECK-NEXT: %[[R:.*]] = "quantum.Rz"(%[[Q]], %[[ANGLE]])
// CHECK-NEXT: "qpu.return"(%[[R]])
module {
  qpu.module @test {
    "qpu.circuit"() <{sym_name = "false_bypass", function_type = (!quantum.qubit<1>, f64) -> (!quantum.qubit<1>)}> ({
    ^bb0(%q: !quantum.qubit<1>, %theta: f64):
      %false = arith.constant false
      scf.if %false {
        %unused = arith.addf %theta, %theta : f64
      }
      %a = "quantum.Rz"(%q, %theta) : (!quantum.qubit<1>, f64) -> !quantum.qubit<1>
      %b = "quantum.Rz"(%a, %theta) : (!quantum.qubit<1>, f64) -> !quantum.qubit<1>
      "qpu.return"(%b) : (!quantum.qubit<1>) -> ()
    }) : () -> ()
  }
}

// -----

// Based on Feynman if-simple. Both paths preserve the control parity.
module {
qpu.module @test [#qpu.target<qubits = 3, coupling = []>] {
// CHECK-LABEL: sym_name = "if_preserves_control_parity"
"qpu.circuit"() <{function_type = (i1, f64, f64) -> (), sym_name = "if_preserves_control_parity"}> ({
^bb0(%cond: i1, %alpha: f64, %beta: f64):
  // CHECK: ^bb0(%[[COND:.*]]: i1, %[[ALPHA:.*]]: f64, %[[BETA:.*]]: f64):
  // CHECK: %[[A:.*]] = "quantum.alloc"
  %a = "quantum.alloc"() : () -> !quantum.qubit<1>
  // CHECK: %[[B:.*]] = "quantum.alloc"
  %b = "quantum.alloc"() : () -> !quantum.qubit<1>
  // CHECK: %[[SUM:.*]] = arith.addf %[[ALPHA]], %[[BETA]] : f64
  // CHECK-NEXT: %[[RZ:.*]] = "quantum.Rz"(%[[A]], %[[SUM]])
  %a1 = "quantum.Rz"(%a, %alpha) : (!quantum.qubit<1>, f64) -> !quantum.qubit<1>
  // CHECK-NEXT: %[[IF:.*]]:2 = scf.if %[[COND]]
  %out:2 = scf.if %cond -> (!quantum.qubit<1>, !quantum.qubit<1>) {
    // CHECK-NEXT: %[[CXA:.*]], %[[CXB:.*]] = "quantum.CNOT"(%[[RZ]], %[[B]])
    %a2, %b2 = "quantum.CNOT"(%a1, %b) : (!quantum.qubit<1>, !quantum.qubit<1>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
    // CHECK-NEXT: scf.yield %[[CXA]], %[[CXB]]
    scf.yield %a2, %b2 : !quantum.qubit<1>, !quantum.qubit<1>
  } else {
    // CHECK: scf.yield %[[RZ]], %[[B]]
    scf.yield %a1, %b : !quantum.qubit<1>, !quantum.qubit<1>
  }
  // CHECK-NOT: "quantum.Rz"
  %a3 = "quantum.Rz"(%out#0, %beta) : (!quantum.qubit<1>, f64) -> !quantum.qubit<1>
  // CHECK: "quantum.deallocate"(%[[IF]]#0)
  "quantum.deallocate"(%a3) : (!quantum.qubit<1>) -> ()
  // CHECK-NEXT: "quantum.deallocate"(%[[IF]]#1)
  "quantum.deallocate"(%out#1) : (!quantum.qubit<1>) -> ()
  "qpu.return"() : () -> ()
}) : () -> ()
}
}

// -----

// One changing arm prevents merging for an unknown guard.
// CHECK-LABEL: sym_name = "changing_arm"
// CHECK-COUNT-2: "quantum.Rz"
// CHECK-NOT: "quantum.Rz"
// CHECK: "qpu.return"
module {
  qpu.module @test {
    "qpu.circuit"() <{sym_name = "changing_arm", function_type = (i1, !quantum.qubit<1>, f64) -> (!quantum.qubit<1>)}> ({
    ^bb0(%cond: i1, %q: !quantum.qubit<1>, %theta: f64):
      %first = "quantum.Rz"(%q, %theta) : (!quantum.qubit<1>, f64) -> !quantum.qubit<1>
      %out = scf.if %cond -> (!quantum.qubit<1>) {
        %x = "quantum.X"(%first) : (!quantum.qubit<1>) -> !quantum.qubit<1>
        scf.yield %x : !quantum.qubit<1>
      } else {
        scf.yield %first : !quantum.qubit<1>
      }
      %last = "quantum.Rz"(%out, %theta) : (!quantum.qubit<1>, f64) -> !quantum.qubit<1>
      "qpu.return"(%last) : (!quantum.qubit<1>) -> ()
    }) : () -> ()
  }
}

// -----

// The selected angle is unavailable at the earlier gate.
// CHECK-LABEL: sym_name = "conditional_angle"
// CHECK-COUNT-2: "quantum.Rz"
// CHECK-NOT: "quantum.Rz"
// CHECK: "qpu.return"
module {
  qpu.module @test {
    "qpu.circuit"() <{sym_name = "conditional_angle", function_type = (i1, !quantum.qubit<1>, f64, f64) -> (!quantum.qubit<1>)}> ({
    ^bb0(%cond: i1, %q: !quantum.qubit<1>, %alpha: f64, %beta: f64):
      %first = "quantum.Rz"(%q, %alpha) : (!quantum.qubit<1>, f64) -> !quantum.qubit<1>
      %out:2 = scf.if %cond -> (!quantum.qubit<1>, f64) {
        scf.yield %first, %alpha : !quantum.qubit<1>, f64
      } else {
        scf.yield %first, %beta : !quantum.qubit<1>, f64
      }
      %last = "quantum.Rz"(%out#0, %out#1) : (!quantum.qubit<1>, f64) -> !quantum.qubit<1>
      "qpu.return"(%last) : (!quantum.qubit<1>) -> ()
    }) : () -> ()
  }
}

// -----

// Non-unitary operations remain barriers even on an unrelated ancilla.
// CHECK-LABEL: sym_name = "ancilla_barrier"
// CHECK-COUNT-2: "quantum.Rz"
// CHECK-NOT: "quantum.Rz"
// CHECK: "qpu.return"
module {
  qpu.module @test {
    "qpu.circuit"() <{sym_name = "ancilla_barrier", function_type = (i1, !quantum.qubit<1>, f64) -> (!quantum.qubit<1>)}> ({
    ^bb0(%cond: i1, %q: !quantum.qubit<1>, %theta: f64):
      %first = "quantum.Rz"(%q, %theta) : (!quantum.qubit<1>, f64) -> !quantum.qubit<1>
      %out = scf.if %cond -> (!quantum.qubit<1>) {
        %ancilla = "quantum.alloc"() : () -> !quantum.qubit<1>
        "quantum.deallocate"(%ancilla) : (!quantum.qubit<1>) -> ()
        scf.yield %first : !quantum.qubit<1>
      } else {
        scf.yield %first : !quantum.qubit<1>
      }
      %last = "quantum.Rz"(%out, %theta) : (!quantum.qubit<1>, f64) -> !quantum.qubit<1>
      "qpu.return"(%last) : (!quantum.qubit<1>) -> ()
    }) : () -> ()
  }
}

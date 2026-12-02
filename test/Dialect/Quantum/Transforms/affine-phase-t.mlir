// RUN: quantum-opt --quantum-affine-phase-merge='target=t' --quantum-verify-linearity --split-input-file %s | FileCheck %s
// RUN: quantum-opt --quantum-affine-phase-merge='target=rz' --quantum-verify-linearity --split-input-file %s | FileCheck %s --check-prefix=RZ

// Each mode optimizes its own family, preserving complete register gates.
// CHECK-LABEL: sym_name = "mixed_family"
// CHECK: ^bb0(%[[Q:.*]]: !quantum.qubit<2>, %[[THETA:.*]]: f64):
// CHECK-NEXT: %[[A:.*]] = "quantum.Rz"(%[[Q]], %[[THETA]])
// CHECK-NEXT: %[[B:.*]] = "quantum.Rz"(%[[A]], %[[THETA]])
// CHECK-NEXT: %[[LANES:.*]]:2 = "quantum.split"(%[[B]])
// CHECK-NEXT: %[[MERGED:.*]] = "quantum.merge"(%[[LANES]]#0, %[[LANES]]#1)
// CHECK-NEXT: "qpu.return"(%[[MERGED]])
// RZ-LABEL: sym_name = "mixed_family"
// RZ: ^bb0(%[[Q:.*]]: !quantum.qubit<2>, %[[THETA:.*]]: f64):
// RZ-NEXT: %[[T:.*]] = "quantum.T"(%[[Q]])
// RZ-NEXT: %[[SUM:.*]] = arith.addf %[[THETA]], %[[THETA]] : f64
// RZ-NEXT: %[[R:.*]] = "quantum.Rz"(%[[T]], %[[SUM]])
// RZ-NEXT: %[[LANES:.*]]:2 = "quantum.split"(%[[R]])
// RZ-NEXT: %[[MERGED:.*]] = "quantum.merge"(%[[LANES]]#0, %[[LANES]]#1)
// RZ-NEXT: %[[TDG:.*]] = "quantum.Tdg"(%[[MERGED]])
// RZ-NEXT: "qpu.return"(%[[TDG]])
module {
  qpu.module @test {
    "qpu.circuit"() <{sym_name = "mixed_family", function_type = (!quantum.qubit<2>, f64) -> (!quantum.qubit<2>)}> ({
    ^bb0(%q: !quantum.qubit<2>, %theta: f64):
      %t = "quantum.T"(%q) : (!quantum.qubit<2>) -> !quantum.qubit<2>
      %a = "quantum.Rz"(%t, %theta) : (!quantum.qubit<2>, f64) -> !quantum.qubit<2>
      %b = "quantum.Rz"(%a, %theta) : (!quantum.qubit<2>, f64) -> !quantum.qubit<2>
      %lanes:2 = "quantum.split"(%b) : (!quantum.qubit<2>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
      %merged = "quantum.merge"(%lanes#0, %lanes#1) : (!quantum.qubit<1>, !quantum.qubit<1>) -> !quantum.qubit<2>
      %tdg = "quantum.Tdg"(%merged) : (!quantum.qubit<2>) -> !quantum.qubit<2>
      "qpu.return"(%tdg) : (!quantum.qubit<2>) -> ()
    }) : () -> ()
  }
}

// -----

// Equal pairs become the corresponding Clifford phase gate.
// CHECK-LABEL: sym_name = "clifford_pairs"
// CHECK: ^bb0(%[[A:.*]]: !quantum.qubit<1>, %[[B:.*]]: !quantum.qubit<1>):
// CHECK-NEXT: %[[S:.*]] = "quantum.S"(%[[A]])
// CHECK-NEXT: %[[SDG:.*]] = "quantum.Sdg"(%[[B]])
// CHECK-NEXT: "qpu.return"(%[[S]], %[[SDG]])
module {
  qpu.module @test {
    "qpu.circuit"() <{sym_name = "clifford_pairs", function_type = (!quantum.qubit<1>, !quantum.qubit<1>) -> (!quantum.qubit<1>, !quantum.qubit<1>)}> ({
    ^bb0(%a: !quantum.qubit<1>, %b: !quantum.qubit<1>):
      %t0 = "quantum.T"(%a) : (!quantum.qubit<1>) -> !quantum.qubit<1>
      %t1 = "quantum.T"(%t0) : (!quantum.qubit<1>) -> !quantum.qubit<1>
      %d0 = "quantum.Tdg"(%b) : (!quantum.qubit<1>) -> !quantum.qubit<1>
      %d1 = "quantum.Tdg"(%d0) : (!quantum.qubit<1>) -> !quantum.qubit<1>
      "qpu.return"(%t1, %d1) : (!quantum.qubit<1>, !quantum.qubit<1>) -> ()
    }) : () -> ()
  }
}

// -----

// Both arms preserve the control predicate of the two outer gates.
// CHECK-LABEL: sym_name = "conditional_t"
// CHECK: ^bb0(%[[COND:.*]]: i1, %[[A:.*]]: !quantum.qubit<1>, %[[B:.*]]: !quantum.qubit<1>):
// CHECK-NEXT: %[[S:.*]] = "quantum.S"(%[[A]])
// CHECK-NEXT: %[[OUT:.*]]:2 = scf.if %[[COND]] -> (!quantum.qubit<1>, !quantum.qubit<1>) {
// CHECK-NEXT: %[[C:.*]], %[[T:.*]] = "quantum.CNOT"(%[[S]], %[[B]])
// CHECK-NEXT: scf.yield %[[C]], %[[T]]
// CHECK-NEXT: } else {
// CHECK-NEXT: scf.yield %[[S]], %[[B]]
// CHECK-NEXT: }
// CHECK-NEXT: "qpu.return"(%[[OUT]]#0, %[[OUT]]#1)
module {
  qpu.module @test {
    "qpu.circuit"() <{sym_name = "conditional_t", function_type = (i1, !quantum.qubit<1>, !quantum.qubit<1>) -> (!quantum.qubit<1>, !quantum.qubit<1>)}> ({
    ^bb0(%cond: i1, %a: !quantum.qubit<1>, %b: !quantum.qubit<1>):
      %t = "quantum.T"(%a) : (!quantum.qubit<1>) -> !quantum.qubit<1>
      %out:2 = scf.if %cond -> (!quantum.qubit<1>, !quantum.qubit<1>) {
        %c, %target = "quantum.CNOT"(%t, %b) : (!quantum.qubit<1>, !quantum.qubit<1>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
        scf.yield %c, %target : !quantum.qubit<1>, !quantum.qubit<1>
      } else {
        scf.yield %t, %b : !quantum.qubit<1>, !quantum.qubit<1>
      }
      %last = "quantum.T"(%out#0) : (!quantum.qubit<1>) -> !quantum.qubit<1>
      "qpu.return"(%last, %out#1) : (!quantum.qubit<1>, !quantum.qubit<1>) -> ()
    }) : () -> ()
  }
}

// -----

// Gates in exclusive arms cannot cancel one another.
// CHECK-LABEL: sym_name = "exclusive_phases"
// CHECK: scf.if
// CHECK-NEXT: %[[T:.*]] = "quantum.T"
// CHECK-NEXT: scf.yield %[[T]]
// CHECK-NEXT: } else {
// CHECK-NEXT: %[[TDG:.*]] = "quantum.Tdg"
// CHECK-NEXT: scf.yield %[[TDG]]
// CHECK-NEXT: }
// CHECK-NEXT: "qpu.return"
module {
  qpu.module @test {
    "qpu.circuit"() <{sym_name = "exclusive_phases", function_type = (i1, !quantum.qubit<1>) -> (!quantum.qubit<1>)}> ({
    ^bb0(%cond: i1, %q: !quantum.qubit<1>):
      %out = scf.if %cond -> (!quantum.qubit<1>) {
        %t = "quantum.T"(%q) : (!quantum.qubit<1>) -> !quantum.qubit<1>
        scf.yield %t : !quantum.qubit<1>
      } else {
        %tdg = "quantum.Tdg"(%q) : (!quantum.qubit<1>) -> !quantum.qubit<1>
        scf.yield %tdg : !quantum.qubit<1>
      }
      "qpu.return"(%out) : (!quantum.qubit<1>) -> ()
    }) : () -> ()
  }
}

// -----

// Complemented predicates have different scalar phase conventions.
// CHECK-LABEL: sym_name = "complemented_phase"
// CHECK: %[[T:.*]] = "quantum.T"
// CHECK-NEXT: %[[X:.*]] = "quantum.X"(%[[T]])
// CHECK-NEXT: %[[TDG:.*]] = "quantum.Tdg"(%[[X]])
// CHECK-NEXT: "qpu.return"(%[[TDG]])
module {
  qpu.module @test {
    "qpu.circuit"() <{sym_name = "complemented_phase", function_type = (!quantum.qubit<1>) -> (!quantum.qubit<1>)}> ({
    ^bb0(%q: !quantum.qubit<1>):
      %t = "quantum.T"(%q) : (!quantum.qubit<1>) -> !quantum.qubit<1>
      %x = "quantum.X"(%t) : (!quantum.qubit<1>) -> !quantum.qubit<1>
      %tdg = "quantum.Tdg"(%x) : (!quantum.qubit<1>) -> !quantum.qubit<1>
      "qpu.return"(%tdg) : (!quantum.qubit<1>) -> ()
    }) : () -> ()
  }
}

// RUN: quantum-opt --quantum-affine-phase-merge="target=t" --split-input-file %s | FileCheck %s --implicit-check-not='"quantum.T"' --implicit-check-not='"quantum.Tdg"'

// Check phase transport and exact native phase identities.

// CHECK-LABEL: sym_name = "exponent_minus_3"
// CHECK: ^bb0(%[[Q:.*]]: !quantum.qubit<2>):
// CHECK-NEXT: %[[S:.*]] = "quantum.Sdg"(%[[Q]])
// CHECK-NEXT: %[[T:.*]] = "quantum.Tdg"(%[[S]])
// CHECK-NEXT: "qpu.return"(%[[T]])
module {
  qpu.module @test {
    "qpu.circuit"() <{sym_name = "exponent_minus_3", function_type = (!quantum.qubit<2>) -> !quantum.qubit<2>}> ({
    ^bb0(%q: !quantum.qubit<2>):
      %g0 = "quantum.Tdg"(%q) : (!quantum.qubit<2>) -> !quantum.qubit<2>
      %g1 = "quantum.Tdg"(%g0) : (!quantum.qubit<2>) -> !quantum.qubit<2>
      %g2 = "quantum.Tdg"(%g1) : (!quantum.qubit<2>) -> !quantum.qubit<2>
      "qpu.return"(%g2) : (!quantum.qubit<2>) -> ()
    }) : () -> ()
  }
}

// -----

// CHECK-LABEL: sym_name = "exponent_3"
// CHECK: ^bb0(%[[Q:.*]]: !quantum.qubit<2>):
// CHECK-NEXT: %[[S:.*]] = "quantum.S"(%[[Q]])
// CHECK-NEXT: %[[T:.*]] = "quantum.T"(%[[S]])
// CHECK-NEXT: "qpu.return"(%[[T]])
module {
  qpu.module @test {
    "qpu.circuit"() <{sym_name = "exponent_3", function_type = (!quantum.qubit<2>) -> !quantum.qubit<2>}> ({
    ^bb0(%q: !quantum.qubit<2>):
      %g0 = "quantum.T"(%q) : (!quantum.qubit<2>) -> !quantum.qubit<2>
      %g1 = "quantum.T"(%g0) : (!quantum.qubit<2>) -> !quantum.qubit<2>
      %g2 = "quantum.T"(%g1) : (!quantum.qubit<2>) -> !quantum.qubit<2>
      "qpu.return"(%g2) : (!quantum.qubit<2>) -> ()
    }) : () -> ()
  }
}

// -----

// CHECK-LABEL: sym_name = "exponent_8"
// CHECK: ^bb0(%[[Q:.*]]: !quantum.qubit<2>):
// CHECK-NEXT: "qpu.return"(%[[Q]])
module {
  qpu.module @test {
    "qpu.circuit"() <{sym_name = "exponent_8", function_type = (!quantum.qubit<2>) -> !quantum.qubit<2>}> ({
    ^bb0(%q: !quantum.qubit<2>):
      %g0 = "quantum.T"(%q) : (!quantum.qubit<2>) -> !quantum.qubit<2>
      %g1 = "quantum.T"(%g0) : (!quantum.qubit<2>) -> !quantum.qubit<2>
      %g2 = "quantum.T"(%g1) : (!quantum.qubit<2>) -> !quantum.qubit<2>
      %g3 = "quantum.T"(%g2) : (!quantum.qubit<2>) -> !quantum.qubit<2>
      %g4 = "quantum.T"(%g3) : (!quantum.qubit<2>) -> !quantum.qubit<2>
      %g5 = "quantum.T"(%g4) : (!quantum.qubit<2>) -> !quantum.qubit<2>
      %g6 = "quantum.T"(%g5) : (!quantum.qubit<2>) -> !quantum.qubit<2>
      %g7 = "quantum.T"(%g6) : (!quantum.qubit<2>) -> !quantum.qubit<2>
      "qpu.return"(%g7) : (!quantum.qubit<2>) -> ()
    }) : () -> ()
  }
}

// -----

// CHECK-LABEL: sym_name = "nested_transport"
// CHECK: %[[LANES:.*]]:2 = "quantum.split"
// CHECK-NEXT: %[[COND:.*]] = arith.cmpf
// CHECK-NEXT: %[[OUT:.*]]:2 = scf.if %[[COND]]
// CHECK-NEXT: %[[INNER:.*]]:2 = scf.if %[[COND]]
// CHECK-NEXT: %[[IC:.*]], %[[IT:.*]] = "quantum.CNOT"(%[[LANES]]#0, %[[LANES]]#1)
// CHECK-NEXT: scf.yield %[[IC]], %[[IT]]
// CHECK: } else {
// CHECK-NEXT: scf.yield %[[LANES]]#0, %[[LANES]]#1
// CHECK: scf.yield %[[INNER]]#0, %[[INNER]]#1
// CHECK: } else {
// CHECK-NEXT: %[[EC:.*]], %[[ET:.*]] = "quantum.CNOT"(%[[LANES]]#0, %[[LANES]]#1)
// CHECK-NEXT: scf.yield %[[EC]], %[[ET]]
// CHECK: %[[MERGE:.*]] = "quantum.merge"(%[[OUT]]#0, %[[OUT]]#1)
// CHECK-NEXT: "qpu.return"(%[[MERGE]])
module {
  qpu.module @test {
    "qpu.circuit"() <{sym_name = "nested_transport", function_type = (!quantum.qubit<2>, f64, f64) -> !quantum.qubit<2>}> ({
    ^bb0(%q: !quantum.qubit<2>, %alpha: f64, %beta: f64):

      %a, %b = "quantum.split"(%q) : (!quantum.qubit<2>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
      %cond = arith.cmpf ogt, %alpha, %beta : f64
      %first = "quantum.T"(%a) : (!quantum.qubit<1>) -> !quantum.qubit<1>

      %out:2 = scf.if %cond -> (!quantum.qubit<1>, !quantum.qubit<1>) {
        %inner:2 = scf.if %cond -> (!quantum.qubit<1>, !quantum.qubit<1>) {
          %c, %t = "quantum.CNOT"(%first, %b) : (!quantum.qubit<1>, !quantum.qubit<1>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
          scf.yield %c, %t : !quantum.qubit<1>, !quantum.qubit<1>
        } else {
          scf.yield %first, %b : !quantum.qubit<1>, !quantum.qubit<1>
        }
        scf.yield %inner#0, %inner#1 : !quantum.qubit<1>, !quantum.qubit<1>
      } else {
        %c, %t = "quantum.CNOT"(%first, %b) : (!quantum.qubit<1>, !quantum.qubit<1>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
        scf.yield %c, %t : !quantum.qubit<1>, !quantum.qubit<1>
      }
      %last = "quantum.Tdg"(%out#0) : (!quantum.qubit<1>) -> !quantum.qubit<1>

      %r = "quantum.merge"(%last, %out#1) : (!quantum.qubit<1>, !quantum.qubit<1>) -> !quantum.qubit<2>
      "qpu.return"(%r) : (!quantum.qubit<2>) -> ()

    }) : () -> ()
  }
}

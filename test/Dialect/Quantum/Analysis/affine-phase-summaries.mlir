// REQUIRES: quantum-test-passes
// RUN: quantum-opt --test-affine-phase --split-input-file %s -o /dev/null | FileCheck %s

// Check selected-arm equalities, independent outputs, and historical parity.

// CHECK-LABEL: circuit unknown
// CHECK: candidate 0 input 0 lane 0 = not-proven
// CHECK-NEXT: candidate 0 input 0 lane 1 = not-proven
// CHECK-NEXT: candidates 0,1 = not-proven
// CHECK-NEXT: parity 0,1 input 0 = proven
module {
  qpu.module @test {
    "qpu.circuit"() <{sym_name = "unknown", function_type = (!quantum.qubit<2>, f64, f64) -> !quantum.qubit<2>}> ({
    ^bb0(%q: !quantum.qubit<2>, %alpha: f64, %beta: f64):
      %cond = arith.cmpf ogt, %alpha, %beta : f64
      %a, %b = "quantum.split"(%q) : (!quantum.qubit<2>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
      %out:2 = scf.if %cond -> (!quantum.qubit<1>, !quantum.qubit<1>) {
        scf.yield %a, %b : !quantum.qubit<1>, !quantum.qubit<1>

      } else {

        %a1, %b1 = "quantum.CNOT"(%a, %b) : (!quantum.qubit<1>, !quantum.qubit<1>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
        %b2, %a2 = "quantum.CNOT"(%b1, %a1) : (!quantum.qubit<1>, !quantum.qubit<1>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
        %a3, %b3 = "quantum.CNOT"(%a2, %b2) : (!quantum.qubit<1>, !quantum.qubit<1>) -> (!quantum.qubit<1>, !quantum.qubit<1>)

        scf.yield %a3, %b3 : !quantum.qubit<1>, !quantum.qubit<1>
      }
      %r0 = "quantum.Rz"(%out#0, %alpha) : (!quantum.qubit<1>, f64) -> !quantum.qubit<1>
      %r1 = "quantum.Rz"(%out#1, %beta) : (!quantum.qubit<1>, f64) -> !quantum.qubit<1>
      %result = "quantum.merge"(%r0, %r1) : (!quantum.qubit<1>, !quantum.qubit<1>) -> !quantum.qubit<2>
      "qpu.return"(%result) : (!quantum.qubit<2>) -> ()

    }) : () -> ()
  }
}

// -----

// CHECK-LABEL: circuit true
// CHECK: candidate 0 input 0 lane 0 = proven
// CHECK-NEXT: candidate 0 input 0 lane 1 = not-proven
// CHECK-NEXT: candidates 0,1 = not-proven
// CHECK-NEXT: parity 0,1 input 0 = proven
module {
  qpu.module @test {
    "qpu.circuit"() <{sym_name = "true", function_type = (!quantum.qubit<2>, f64, f64) -> !quantum.qubit<2>}> ({
    ^bb0(%q: !quantum.qubit<2>, %alpha: f64, %beta: f64):
      %cond = arith.constant true
      %a, %b = "quantum.split"(%q) : (!quantum.qubit<2>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
      %out:2 = scf.if %cond -> (!quantum.qubit<1>, !quantum.qubit<1>) {
        scf.yield %a, %b : !quantum.qubit<1>, !quantum.qubit<1>

      } else {

        %a1, %b1 = "quantum.CNOT"(%a, %b) : (!quantum.qubit<1>, !quantum.qubit<1>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
        %b2, %a2 = "quantum.CNOT"(%b1, %a1) : (!quantum.qubit<1>, !quantum.qubit<1>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
        %a3, %b3 = "quantum.CNOT"(%a2, %b2) : (!quantum.qubit<1>, !quantum.qubit<1>) -> (!quantum.qubit<1>, !quantum.qubit<1>)

        scf.yield %a3, %b3 : !quantum.qubit<1>, !quantum.qubit<1>
      }
      %r0 = "quantum.Rz"(%out#0, %alpha) : (!quantum.qubit<1>, f64) -> !quantum.qubit<1>
      %r1 = "quantum.Rz"(%out#1, %beta) : (!quantum.qubit<1>, f64) -> !quantum.qubit<1>
      %result = "quantum.merge"(%r0, %r1) : (!quantum.qubit<1>, !quantum.qubit<1>) -> !quantum.qubit<2>
      "qpu.return"(%result) : (!quantum.qubit<2>) -> ()

    }) : () -> ()
  }
}

// -----

// CHECK-LABEL: circuit false
// CHECK: candidate 0 input 0 lane 0 = not-proven
// CHECK-NEXT: candidate 0 input 0 lane 1 = proven
// CHECK-NEXT: candidates 0,1 = not-proven
// CHECK-NEXT: parity 0,1 input 0 = proven
module {
  qpu.module @test {
    "qpu.circuit"() <{sym_name = "false", function_type = (!quantum.qubit<2>, f64, f64) -> !quantum.qubit<2>}> ({
    ^bb0(%q: !quantum.qubit<2>, %alpha: f64, %beta: f64):
      %cond = arith.constant false
      %a, %b = "quantum.split"(%q) : (!quantum.qubit<2>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
      %out:2 = scf.if %cond -> (!quantum.qubit<1>, !quantum.qubit<1>) {
        scf.yield %a, %b : !quantum.qubit<1>, !quantum.qubit<1>

      } else {

        %a1, %b1 = "quantum.CNOT"(%a, %b) : (!quantum.qubit<1>, !quantum.qubit<1>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
        %b2, %a2 = "quantum.CNOT"(%b1, %a1) : (!quantum.qubit<1>, !quantum.qubit<1>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
        %a3, %b3 = "quantum.CNOT"(%a2, %b2) : (!quantum.qubit<1>, !quantum.qubit<1>) -> (!quantum.qubit<1>, !quantum.qubit<1>)

        scf.yield %a3, %b3 : !quantum.qubit<1>, !quantum.qubit<1>
      }
      %r0 = "quantum.Rz"(%out#0, %alpha) : (!quantum.qubit<1>, f64) -> !quantum.qubit<1>
      %r1 = "quantum.Rz"(%out#1, %beta) : (!quantum.qubit<1>, f64) -> !quantum.qubit<1>
      %result = "quantum.merge"(%r0, %r1) : (!quantum.qubit<1>, !quantum.qubit<1>) -> !quantum.qubit<2>
      "qpu.return"(%result) : (!quantum.qubit<2>) -> ()

    }) : () -> ()
  }
}

// -----

// CHECK-LABEL: circuit independent
// CHECK: candidate 0 input 0 lane 0 = not-proven
// CHECK-NEXT: candidate 0 input 0 lane 1 = not-proven
// CHECK-NEXT: candidates 0,1 = not-proven
// CHECK-NEXT: parity 0,1 input 0 = not-proven
module {
  qpu.module @test {
    "qpu.circuit"() <{sym_name = "independent", function_type = (!quantum.qubit<2>, f64, f64) -> !quantum.qubit<2>}> ({
    ^bb0(%q: !quantum.qubit<2>, %alpha: f64, %beta: f64):
      %cond = arith.cmpf ogt, %alpha, %beta : f64
      %a, %b = "quantum.split"(%q) : (!quantum.qubit<2>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
      %out:2 = scf.if %cond -> (!quantum.qubit<1>, !quantum.qubit<1>) {

        %a3 = "quantum.H"(%a) : (!quantum.qubit<1>) -> !quantum.qubit<1>
        %b3 = "quantum.H"(%b) : (!quantum.qubit<1>) -> !quantum.qubit<1>
        scf.yield %a3, %b3 : !quantum.qubit<1>, !quantum.qubit<1>

      } else {

        %a3 = "quantum.H"(%a) : (!quantum.qubit<1>) -> !quantum.qubit<1>
        %b3 = "quantum.H"(%b) : (!quantum.qubit<1>) -> !quantum.qubit<1>

        scf.yield %a3, %b3 : !quantum.qubit<1>, !quantum.qubit<1>
      }
      %r0 = "quantum.Rz"(%out#0, %alpha) : (!quantum.qubit<1>, f64) -> !quantum.qubit<1>
      %r1 = "quantum.Rz"(%out#1, %beta) : (!quantum.qubit<1>, f64) -> !quantum.qubit<1>
      %result = "quantum.merge"(%r0, %r1) : (!quantum.qubit<1>, !quantum.qubit<1>) -> !quantum.qubit<2>
      "qpu.return"(%result) : (!quantum.qubit<2>) -> ()

    }) : () -> ()
  }
}

// -----

// CHECK-LABEL: circuit nested
// CHECK: candidate 0 input 0 lane 0 = not-proven
// CHECK-NEXT: candidate 0 input 0 lane 1 = not-proven
// CHECK-NEXT: candidates 0,1 = not-proven
// CHECK-NEXT: parity 0,1 input 0 = proven
module {
  qpu.module @test {
    "qpu.circuit"() <{sym_name = "nested", function_type = (!quantum.qubit<2>, f64, f64) -> !quantum.qubit<2>}> ({
    ^bb0(%q: !quantum.qubit<2>, %alpha: f64, %beta: f64):
      %cond = arith.constant true
      %a, %b = "quantum.split"(%q) : (!quantum.qubit<2>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
      %out:2 = scf.if %cond -> (!quantum.qubit<1>, !quantum.qubit<1>) {

        %inner:2 = scf.if %cond -> (!quantum.qubit<1>, !quantum.qubit<1>) {
          scf.yield %a, %b : !quantum.qubit<1>, !quantum.qubit<1>
        } else {
          scf.yield %b, %a : !quantum.qubit<1>, !quantum.qubit<1>
        }
        scf.yield %inner#0, %inner#1 : !quantum.qubit<1>, !quantum.qubit<1>

      } else {

        %a1, %b1 = "quantum.CNOT"(%a, %b) : (!quantum.qubit<1>, !quantum.qubit<1>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
        %b2, %a2 = "quantum.CNOT"(%b1, %a1) : (!quantum.qubit<1>, !quantum.qubit<1>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
        %a3, %b3 = "quantum.CNOT"(%a2, %b2) : (!quantum.qubit<1>, !quantum.qubit<1>) -> (!quantum.qubit<1>, !quantum.qubit<1>)

        scf.yield %a3, %b3 : !quantum.qubit<1>, !quantum.qubit<1>
      }
      %r0 = "quantum.Rz"(%out#0, %alpha) : (!quantum.qubit<1>, f64) -> !quantum.qubit<1>
      %r1 = "quantum.Rz"(%out#1, %beta) : (!quantum.qubit<1>, f64) -> !quantum.qubit<1>
      %result = "quantum.merge"(%r0, %r1) : (!quantum.qubit<1>, !quantum.qubit<1>) -> !quantum.qubit<2>
      "qpu.return"(%result) : (!quantum.qubit<2>) -> ()

    }) : () -> ()
  }
}

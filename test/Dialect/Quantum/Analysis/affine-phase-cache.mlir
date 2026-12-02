// REQUIRES: quantum-test-passes
// RUN: quantum-opt --pass-pipeline='builtin.module(test-affine-phase-cache,quantum-affine-phase-merge,test-affine-phase-cache)' --split-input-file %s -o /dev/null | FileCheck %s

// CHECK: changed cached=0
// CHECK-NEXT: changed cached=0
module {
  qpu.module @test {
    "qpu.circuit"() <{sym_name = "changed", function_type = (!quantum.qubit<2>, f64, f64) -> !quantum.qubit<2>}> ({
    ^bb0(%q: !quantum.qubit<2>, %alpha: f64, %beta: f64):

      %r0 = "quantum.Rz"(%q, %alpha) : (!quantum.qubit<2>, f64) -> !quantum.qubit<2>
      %r = "quantum.Rz"(%r0, %beta) : (!quantum.qubit<2>, f64) -> !quantum.qubit<2>
      "qpu.return"(%r) : (!quantum.qubit<2>) -> ()

    }) : () -> ()
  }
}

// -----

// CHECK: unchanged cached=0
// CHECK-NEXT: unchanged cached=1
module {
  qpu.module @test {
    "qpu.circuit"() <{sym_name = "unchanged", function_type = (!quantum.qubit<2>, f64, f64) -> !quantum.qubit<2>}> ({
    ^bb0(%q: !quantum.qubit<2>, %alpha: f64, %beta: f64):

      %r = "quantum.Rz"(%q, %alpha) : (!quantum.qubit<2>, f64) -> !quantum.qubit<2>
      "qpu.return"(%r) : (!quantum.qubit<2>) -> ()

    }) : () -> ()
  }
}

// RUN: not quantum-opt --quantum-affine-phase-merge --mlir-print-ir-after-failure --mlir-disable-threading %s -o /dev/null 2>&1 | FileCheck %s

// A rejected circuit must be diagnosed before any earlier rotations merge.
// CHECK: affine phase analysis failed: quantum primitive or effect is outside the eligible set
// CHECK: IR Dump After AffinePhaseMerge Failed
// CHECK: sym_name = "failure_atomicity"
// CHECK: ^bb0(%[[Q:.*]]: !quantum.qubit<2>, %[[A:.*]]: f64, %[[B:.*]]: f64):
// CHECK-NEXT: %[[FIRST:.*]] = "quantum.Rz"(%[[Q]], %[[A]])
// CHECK-NEXT: %[[SECOND:.*]] = "quantum.Rz"(%[[FIRST]], %[[B]])
// CHECK-NEXT: %[[Z:.*]] = "quantum.Z"(%[[SECOND]])
// CHECK-NEXT: "qpu.return"(%[[Z]])
module {
  qpu.module @test {
    "qpu.circuit"() <{sym_name = "failure_atomicity", function_type = (!quantum.qubit<2>, f64, f64) -> !quantum.qubit<2>}> ({
    ^bb0(%q: !quantum.qubit<2>, %alpha: f64, %beta: f64):

      %r0 = "quantum.Rz"(%q, %alpha) : (!quantum.qubit<2>, f64) -> !quantum.qubit<2>
      %r1 = "quantum.Rz"(%r0, %beta) : (!quantum.qubit<2>, f64) -> !quantum.qubit<2>
      %z = "quantum.Z"(%r1) : (!quantum.qubit<2>) -> !quantum.qubit<2>
      "qpu.return"(%z) : (!quantum.qubit<2>) -> ()

    }) : () -> ()
  }
}

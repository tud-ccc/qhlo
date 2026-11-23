// RUN: quantum-opt --quantum-phase-poly-merge --quantum-verify-linearity %s | FileCheck %s --enable-var-scope
// RUN: quantum-opt %s > %t.before
// RUN: quantum-opt --quantum-affine-phase-merge %s > %t.quiet 2> %t.quiet-err
// RUN: diff %t.before %t.quiet
// RUN: test ! -s %t.quiet-err
// RUN: quantum-opt --quantum-affine-phase-merge="dump-analysis" %s > %t.after 2> %t.analysis
// RUN: diff %t.before %t.after
// RUN: FileCheck %s --check-prefix=AFFINE-ANALYSIS < %t.analysis
// RUN: quantum-opt --quantum-affine-phase-merge="dump-analysis" %s -o /dev/null 2> %t.analysis-again
// RUN: diff %t.analysis %t.analysis-again

// Symbolic identities do not require a hardware target. Register elements and
// subsequent allocations must have distinct identities, local to each circuit.
module {
qpu.module @test {
// CHECK-LABEL: sym_name = "register_offsets"
"qpu.circuit"() <{function_type = (f64, f64) -> (), sym_name = "register_offsets"}> ({
^bb0(%alpha: f64, %beta: f64):
  // CHECK: ^bb0(%[[ALPHA:.*]]: f64, %[[BETA:.*]]: f64):
  // CHECK-NEXT: %[[REG:.*]] = "quantum.alloc"() : () -> !quantum.qubit<2>
  %reg = "quantum.alloc"() : () -> !quantum.qubit<2>
  // CHECK-NEXT: %[[C:.*]] = "quantum.alloc"() : () -> !quantum.qubit<1>
  %c = "quantum.alloc"() : () -> !quantum.qubit<1>
  // CHECK-NEXT: %[[SPLIT:.*]]:2 = "quantum.split"(%[[REG]])
  %a, %b = "quantum.split"(%reg) : (!quantum.qubit<2>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
  // CHECK-NEXT: %[[SUM0:.*]] = arith.addf %[[ALPHA]], %[[BETA]] : f64
  // CHECK-NEXT: %[[RZ0:.*]] = "quantum.Rz"(%[[SPLIT]]#0, %[[SUM0]])
  %a1 = "quantum.Rz"(%a, %alpha) : (!quantum.qubit<1>, f64) -> !quantum.qubit<1>
  %a2 = "quantum.Rz"(%a1, %beta) : (!quantum.qubit<1>, f64) -> !quantum.qubit<1>
  // CHECK-NEXT: %[[SUM1:.*]] = arith.addf %[[ALPHA]], %[[BETA]] : f64
  // CHECK-NEXT: %[[RZ1:.*]] = "quantum.Rz"(%[[SPLIT]]#1, %[[SUM1]])
  %b1 = "quantum.Rz"(%b, %alpha) : (!quantum.qubit<1>, f64) -> !quantum.qubit<1>
  %b2 = "quantum.Rz"(%b1, %beta) : (!quantum.qubit<1>, f64) -> !quantum.qubit<1>
  // CHECK-NEXT: %[[SUM2:.*]] = arith.addf %[[ALPHA]], %[[BETA]] : f64
  // CHECK-NEXT: %[[RZ2:.*]] = "quantum.Rz"(%[[C]], %[[SUM2]])
  %c1 = "quantum.Rz"(%c, %alpha) : (!quantum.qubit<1>, f64) -> !quantum.qubit<1>
  %c2 = "quantum.Rz"(%c1, %beta) : (!quantum.qubit<1>, f64) -> !quantum.qubit<1>
  // CHECK-NEXT: "quantum.deallocate"(%[[RZ0]])
  "quantum.deallocate"(%a2) : (!quantum.qubit<1>) -> ()
  // CHECK-NEXT: "quantum.deallocate"(%[[RZ1]])
  "quantum.deallocate"(%b2) : (!quantum.qubit<1>) -> ()
  // CHECK-NEXT: "quantum.deallocate"(%[[RZ2]])
  "quantum.deallocate"(%c2) : (!quantum.qubit<1>) -> ()
  // CHECK-NEXT: "qpu.return"()
  "qpu.return"() : () -> ()
}) : () -> ()

// CHECK-LABEL: sym_name = "independent_circuit"
"qpu.circuit"() <{function_type = (f64, f64) -> (), sym_name = "independent_circuit"}> ({
^bb0(%alpha: f64, %beta: f64):
  // CHECK: ^bb0(%[[ALPHA:.*]]: f64, %[[BETA:.*]]: f64):
  // CHECK-NEXT: %[[REG:.*]] = "quantum.alloc"() : () -> !quantum.qubit<2>
  %reg = "quantum.alloc"() : () -> !quantum.qubit<2>
  // CHECK-NEXT: %[[C:.*]] = "quantum.alloc"() : () -> !quantum.qubit<1>
  %c = "quantum.alloc"() : () -> !quantum.qubit<1>
  // CHECK-NEXT: %[[SPLIT:.*]]:2 = "quantum.split"(%[[REG]])
  %a, %b = "quantum.split"(%reg) : (!quantum.qubit<2>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
  // CHECK-NEXT: %[[SUM0:.*]] = arith.addf %[[ALPHA]], %[[BETA]] : f64
  // CHECK-NEXT: %[[RZ0:.*]] = "quantum.Rz"(%[[SPLIT]]#0, %[[SUM0]])
  %a1 = "quantum.Rz"(%a, %alpha) : (!quantum.qubit<1>, f64) -> !quantum.qubit<1>
  %a2 = "quantum.Rz"(%a1, %beta) : (!quantum.qubit<1>, f64) -> !quantum.qubit<1>
  // CHECK-NEXT: %[[SUM1:.*]] = arith.addf %[[ALPHA]], %[[BETA]] : f64
  // CHECK-NEXT: %[[RZ1:.*]] = "quantum.Rz"(%[[SPLIT]]#1, %[[SUM1]])
  %b1 = "quantum.Rz"(%b, %alpha) : (!quantum.qubit<1>, f64) -> !quantum.qubit<1>
  %b2 = "quantum.Rz"(%b1, %beta) : (!quantum.qubit<1>, f64) -> !quantum.qubit<1>
  // CHECK-NEXT: %[[SUM2:.*]] = arith.addf %[[ALPHA]], %[[BETA]] : f64
  // CHECK-NEXT: %[[RZ2:.*]] = "quantum.Rz"(%[[C]], %[[SUM2]])
  %c1 = "quantum.Rz"(%c, %alpha) : (!quantum.qubit<1>, f64) -> !quantum.qubit<1>
  %c2 = "quantum.Rz"(%c1, %beta) : (!quantum.qubit<1>, f64) -> !quantum.qubit<1>
  // CHECK-NEXT: "quantum.deallocate"(%[[RZ0]])
  "quantum.deallocate"(%a2) : (!quantum.qubit<1>) -> ()
  // CHECK-NEXT: "quantum.deallocate"(%[[RZ1]])
  "quantum.deallocate"(%b2) : (!quantum.qubit<1>) -> ()
  // CHECK-NEXT: "quantum.deallocate"(%[[RZ2]])
  "quantum.deallocate"(%c2) : (!quantum.qubit<1>) -> ()
  // CHECK-NEXT: "qpu.return"()
  "qpu.return"() : () -> ()
}) : () -> ()

}
}

// AFFINE-ANALYSIS-LABEL: affine-phase circuit #0 @register_offsets: supported
// AFFINE-ANALYSIS: symbol s0 = %op0.0[0] (quantum.alloc)
// AFFINE-ANALYSIS-NEXT: symbol s1 = %op0.0[1] (quantum.alloc)
// AFFINE-ANALYSIS-NEXT: symbol s2 = %op1.0[0] (quantum.alloc)
// AFFINE-ANALYSIS: value %op2.0 (quantum.split) = [s0]
// AFFINE-ANALYSIS-NEXT: value %op2.1 (quantum.split) = [s1]
// AFFINE-ANALYSIS: event #0 {{.*}} predicates=[s0] theta=%arg0
// AFFINE-ANALYSIS: event #1 {{.*}} predicates=[s0] theta=%arg1
// AFFINE-ANALYSIS: event #2 {{.*}} predicates=[s1] theta=%arg0
// AFFINE-ANALYSIS: event #4 {{.*}} predicates=[s2] theta=%arg0
// AFFINE-ANALYSIS-LABEL: affine-phase circuit #1 @independent_circuit: supported
// AFFINE-ANALYSIS-NEXT: symbol s0 = %op0.0[0] (quantum.alloc)
// AFFINE-ANALYSIS-NEXT: symbol s1 = %op0.0[1] (quantum.alloc)
// AFFINE-ANALYSIS-NEXT: symbol s2 = %op1.0[0] (quantum.alloc)
// AFFINE-ANALYSIS: event #0 {{.*}} predicates=[s0] theta=%arg0
// AFFINE-ANALYSIS: event #2 {{.*}} predicates=[s1] theta=%arg0
// AFFINE-ANALYSIS: event #4 {{.*}} predicates=[s2] theta=%arg0
// AFFINE-ANALYSIS: events=6 predicate-refs=6 unique-predicates=3

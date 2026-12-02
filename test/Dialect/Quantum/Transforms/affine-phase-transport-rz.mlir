// RUN: quantum-opt --quantum-affine-phase-merge="target=rz" --split-input-file %s | FileCheck %s --implicit-check-not='"quantum.Rz"'

// Check phase transport and exact native phase identities.

// CHECK-LABEL: sym_name = "wire_exchange"
// CHECK: ^bb0(%[[Q:.*]]: !quantum.qubit<2>, %[[A:.*]]: f64, %[[B:.*]]: f64):
// CHECK-NEXT: %[[LANES:.*]]:2 = "quantum.split"(%[[Q]])
// CHECK-NEXT: %[[H:.*]] = "quantum.H"(%[[LANES]]#0)
// CHECK-NEXT: %[[SUM:.*]] = arith.addf %[[A]], %[[B]]
// CHECK-NEXT: %[[RZ:.*]] = "quantum.Rz"(%[[LANES]]#1, %[[SUM]])
// CHECK-NEXT: %[[C0:.*]], %[[T0:.*]] = "quantum.CNOT"(%[[H]], %[[RZ]])
// CHECK-NEXT: %[[C1:.*]], %[[T1:.*]] = "quantum.CNOT"(%[[T0]], %[[C0]])
// CHECK-NEXT: %[[C2:.*]], %[[T2:.*]] = "quantum.CNOT"(%[[T1]], %[[C1]])
// CHECK-NEXT: %[[MERGE:.*]] = "quantum.merge"(%[[C2]], %[[T2]])
// CHECK-NEXT: "qpu.return"(%[[MERGE]])
module {
  qpu.module @test {
    "qpu.circuit"() <{sym_name = "wire_exchange", function_type = (!quantum.qubit<2>, f64, f64) -> !quantum.qubit<2>}> ({
    ^bb0(%q: !quantum.qubit<2>, %alpha: f64, %beta: f64):

      %a, %b = "quantum.split"(%q) : (!quantum.qubit<2>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
      %h = "quantum.H"(%a) : (!quantum.qubit<1>) -> !quantum.qubit<1>
      %r0 = "quantum.Rz"(%b, %alpha) : (!quantum.qubit<1>, f64) -> !quantum.qubit<1>
      %c0, %t0 = "quantum.CNOT"(%h, %r0) : (!quantum.qubit<1>, !quantum.qubit<1>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
      %c1, %t1 = "quantum.CNOT"(%t0, %c0) : (!quantum.qubit<1>, !quantum.qubit<1>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
      %c2, %t2 = "quantum.CNOT"(%t1, %c1) : (!quantum.qubit<1>, !quantum.qubit<1>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
      %r1 = "quantum.Rz"(%c2, %beta) : (!quantum.qubit<1>, f64) -> !quantum.qubit<1>
      %r = "quantum.merge"(%r1, %t2) : (!quantum.qubit<1>, !quantum.qubit<1>) -> !quantum.qubit<2>
      "qpu.return"(%r) : (!quantum.qubit<2>) -> ()

    }) : () -> ()
  }
}

// -----

// CHECK-LABEL: sym_name = "nested_transport"
// CHECK: ^bb0(%[[Q:.*]]: !quantum.qubit<2>, %[[A:.*]]: f64, %[[B:.*]]: f64):
// CHECK-NEXT: %[[LANES:.*]]:2 = "quantum.split"(%[[Q]])
// CHECK-NEXT: %[[COND:.*]] = arith.cmpf ogt, %[[A]], %[[B]]
// CHECK-NEXT: %[[SUM:.*]] = arith.addf %[[A]], %[[B]]
// CHECK-NEXT: %[[RZ:.*]] = "quantum.Rz"(%[[LANES]]#0, %[[SUM]])
// CHECK-NEXT: %[[OUT:.*]]:2 = scf.if %[[COND]]
// CHECK-NEXT: %[[INNER:.*]]:2 = scf.if %[[COND]]
// CHECK-NEXT: %[[IC:.*]], %[[IT:.*]] = "quantum.CNOT"(%[[RZ]], %[[LANES]]#1)
// CHECK-NEXT: scf.yield %[[IC]], %[[IT]]
// CHECK: } else {
// CHECK-NEXT: scf.yield %[[RZ]], %[[LANES]]#1
// CHECK: scf.yield %[[INNER]]#0, %[[INNER]]#1
// CHECK: } else {
// CHECK-NEXT: %[[EC:.*]], %[[ET:.*]] = "quantum.CNOT"(%[[RZ]], %[[LANES]]#1)
// CHECK-NEXT: scf.yield %[[EC]], %[[ET]]
// CHECK: %[[MERGE:.*]] = "quantum.merge"(%[[OUT]]#0, %[[OUT]]#1)
// CHECK-NEXT: "qpu.return"(%[[MERGE]])
module {
  qpu.module @test {
    "qpu.circuit"() <{sym_name = "nested_transport", function_type = (!quantum.qubit<2>, f64, f64) -> !quantum.qubit<2>}> ({
    ^bb0(%q: !quantum.qubit<2>, %alpha: f64, %beta: f64):

      %a, %b = "quantum.split"(%q) : (!quantum.qubit<2>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
      %cond = arith.cmpf ogt, %alpha, %beta : f64
      %first = "quantum.Rz"(%a, %alpha) : (!quantum.qubit<1>, f64) -> !quantum.qubit<1>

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
      %last = "quantum.Rz"(%out#0, %beta) : (!quantum.qubit<1>, f64) -> !quantum.qubit<1>

      %r = "quantum.merge"(%last, %out#1) : (!quantum.qubit<1>, !quantum.qubit<1>) -> !quantum.qubit<2>
      "qpu.return"(%r) : (!quantum.qubit<2>) -> ()

    }) : () -> ()
  }
}

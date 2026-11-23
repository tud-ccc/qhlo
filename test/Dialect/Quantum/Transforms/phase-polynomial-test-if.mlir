// RUN: quantum-opt --quantum-affine-phase-merge --quantum-verify-linearity -split-input-file %s | FileCheck %s --enable-var-scope

// Identity and SWAP preserve the joint parity a XOR b, while individual output
// parities differ between paths. The CNOT after the join exposes that invariant
// on its target output.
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

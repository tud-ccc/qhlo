// RUN: quantum-opt %s --convert-quantum-to-qillr --verify-diagnostics

func.func @permuted_yield(%c: !quantum.qubit<1>, %q: !quantum.qubit<2>) {
  // A conditional permutation needs synthesis, not unconditional reference rewiring.
  // expected-error @+1 {{requires a known, path-independent register mapping}}
  %r:2 = quantum.ctrl (%c, %q) : (!quantum.qubit<1>, !quantum.qubit<2>) -> (!quantum.qubit<1>, !quantum.qubit<2>) {
  ^bb0(%t: !quantum.qubit<2>):
    %a, %b = quantum.split %t : (!quantum.qubit<2>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
    %reversed = quantum.merge %b, %a : (!quantum.qubit<1>, !quantum.qubit<1>) -> !quantum.qubit<2>
    quantum.yield %reversed : !quantum.qubit<2>
  }
  return
}

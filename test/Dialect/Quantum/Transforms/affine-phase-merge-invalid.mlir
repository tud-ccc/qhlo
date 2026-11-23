// RUN: quantum-opt --quantum-affine-phase-merge --split-input-file --verify-diagnostics %s -o /dev/null

module {
  qpu.module @test {
    "qpu.circuit"() <{sym_name = "unsupported_region", function_type = (i1) -> ()}> ({
    ^bb0(%condition: i1):
      // expected-error @+1 {{region or CFG structure requires summary support}}
      scf.if %condition { scf.yield }
      "qpu.return"() : () -> ()
    }) : () -> ()
  }
}

// -----

module {
  qpu.module @test {
    "quantum.gate"() <{sym_name = "helper", function_type = (!quantum.qubit<1>) -> (!quantum.qubit<1>)}> ({
    ^bb0(%q: !quantum.qubit<1>):
      "quantum.return"(%q) : (!quantum.qubit<1>) -> ()
    }) : () -> ()
    "qpu.circuit"() <{sym_name = "unsupported_call", function_type = (!quantum.qubit<1>) -> (!quantum.qubit<1>)}> ({
    ^bb0(%q: !quantum.qubit<1>):
      // expected-error @+1 {{gate definitions, calls, and returns require summary support}}
      %r = "quantum.call"(%q) <{callee = @helper}> : (!quantum.qubit<1>) -> !quantum.qubit<1>
      "qpu.return"(%r) : (!quantum.qubit<1>) -> ()
    }) : () -> ()
  }
}

// -----

module {
  qpu.module @test {
    "qpu.circuit"() <{sym_name = "unsupported_reset", function_type = (!quantum.qubit<1>) -> (!quantum.qubit<1>)}> ({
    ^bb0(%q: !quantum.qubit<1>):
      // expected-error @+1 {{quantum primitive or effect is outside the eligible set}}
      %r = "quantum.reset"(%q) : (!quantum.qubit<1>) -> !quantum.qubit<1>
      "qpu.return"(%r) : (!quantum.qubit<1>) -> ()
    }) : () -> ()
  }
}

// -----

// Return operands must respect unique qubit consumption too.
module {
  qpu.module @test {
    "qpu.circuit"() <{sym_name = "duplicate_return", function_type = (!quantum.qubit<1>) -> (!quantum.qubit<1>, !quantum.qubit<1>)}> ({
    ^bb0(%q: !quantum.qubit<1>):
      // expected-error @+1 {{straight-line execution requires uniquely consumed qubit operands}}
      "qpu.return"(%q, %q) : (!quantum.qubit<1>, !quantum.qubit<1>) -> ()
    }) : () -> ()
  }
}

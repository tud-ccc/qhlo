// RUN: quantum-opt --quantum-affine-phase-merge --split-input-file --verify-diagnostics %s -o /dev/null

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


// Static eligibility is checked even in an unreachable arm.
module {
  qpu.module @test {
    "qpu.circuit"() <{sym_name = "dead_unsupported_gate", function_type = (!quantum.qubit<1>) -> (!quantum.qubit<1>)}> ({
    ^bb0(%q: !quantum.qubit<1>):
      %false = arith.constant false
      scf.if %false {
        // expected-error @+1 {{quantum primitive or effect is outside the eligible set}}
        %z = "quantum.Z"(%q) : (!quantum.qubit<1>) -> !quantum.qubit<1>
        "quantum.deallocate"(%z) : (!quantum.qubit<1>) -> ()
      }
      "qpu.return"(%q) : (!quantum.qubit<1>) -> ()
    }) : () -> ()
  }
}

// -----

// Exclusivity does not permit duplicating an arm's yielded qubits.
module {
  qpu.module @test {
    "qpu.circuit"() <{sym_name = "duplicate_yield", function_type = (i1, !quantum.qubit<1>, !quantum.qubit<1>) -> (!quantum.qubit<1>, !quantum.qubit<1>)}> ({
    ^bb0(%cond: i1, %a: !quantum.qubit<1>, %b: !quantum.qubit<1>):
      %r:2 = scf.if %cond -> (!quantum.qubit<1>, !quantum.qubit<1>) {
        "quantum.deallocate"(%b) : (!quantum.qubit<1>) -> ()
        // expected-error @+1 {{quantum operands must be uniquely consumed on each executable path}}
        scf.yield %a, %a : !quantum.qubit<1>, !quantum.qubit<1>
      } else {
        scf.yield %a, %b : !quantum.qubit<1>, !quantum.qubit<1>
      }
      "qpu.return"(%r#0, %r#1) : (!quantum.qubit<1>, !quantum.qubit<1>) -> ()
    }) : () -> ()
  }
}

// -----

// Nested symbol tables own other circuits; their bodies must remain opaque.
module {
  qpu.module @test {
    "qpu.circuit"() <{sym_name = "nested_owner", function_type = (i1) -> ()}> ({
    ^bb0(%cond: i1):
      scf.if %cond {
        // expected-error @+1 {{region or CFG structure requires summary support}}
        builtin.module {
          qpu.module @inner {
            "qpu.circuit"() <{sym_name = "nested", function_type = () -> ()}> ({
              %q = "quantum.alloc"() : () -> !quantum.qubit<1>
              %z = "quantum.Z"(%q) : (!quantum.qubit<1>) -> !quantum.qubit<1>
              "quantum.deallocate"(%z) : (!quantum.qubit<1>) -> ()
              "qpu.return"() : () -> ()
            }) : () -> ()
          }
        }
      }
      "qpu.return"() : () -> ()
    }) : () -> ()
  }
}

// -----

// Reject CFGs before the dense framework can process their edges.
module {
  qpu.module @test {
    // expected-error @+1 {{execution requires a single straight-line block}}
    "qpu.circuit"() <{sym_name = "unsupported_cfg", function_type = () -> ()}> ({
      cf.br ^exit
    ^exit:
      "qpu.return"() : () -> ()
    }) : () -> ()
  }
}

// -----

// RegionBranchOpInterface alone does not make loops eligible.
module {
  qpu.module @test {
    "qpu.circuit"() <{sym_name = "unsupported_while", function_type = () -> ()}> ({
      // expected-error @+1 {{region or CFG structure requires summary support}}
      scf.while : () -> () {
        %false = arith.constant false
        scf.condition(%false)
      } do {
        scf.yield
      }
      "qpu.return"() : () -> ()
    }) : () -> ()
  }
}

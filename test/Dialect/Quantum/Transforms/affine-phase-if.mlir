// RUN: quantum-opt --quantum-affine-phase-merge --split-input-file --verify-diagnostics %s -o /dev/null

// Exclusive arms may consume the same captures. Summaries remain deferred.
module {
  qpu.module @test {
    "qpu.circuit"() <{sym_name = "captured_tuple", function_type = (i1, !quantum.qubit<1>, f64, !quantum.qubit<1>) -> (!quantum.qubit<1>, f64, !quantum.qubit<1>)}> ({
    ^bb0(%cond: i1, %a: !quantum.qubit<1>, %theta: f64, %b: !quantum.qubit<1>):
      // expected-error @+1 {{conditional summary execution is not implemented}}
      %r:3 = scf.if %cond -> (!quantum.qubit<1>, f64, !quantum.qubit<1>) {
        %x = "quantum.X"(%a) : (!quantum.qubit<1>) -> !quantum.qubit<1>
        scf.yield %x, %theta, %b : !quantum.qubit<1>, f64, !quantum.qubit<1>
      } else {
        %x = "quantum.X"(%a) : (!quantum.qubit<1>) -> !quantum.qubit<1>
        scf.yield %b, %theta, %x : !quantum.qubit<1>, f64, !quantum.qubit<1>
      }
      "qpu.return"(%r#0, %r#1, %r#2) : (!quantum.qubit<1>, f64, !quantum.qubit<1>) -> ()
    }) : () -> ()
  }
}

// -----

// A result-free if has a direct parent edge when the else region is absent.
module {
  qpu.module @test {
    "qpu.circuit"() <{sym_name = "no_else", function_type = (i1, f64) -> ()}> ({
    ^bb0(%cond: i1, %theta: f64):
      // expected-error @+1 {{conditional summary execution is not implemented}}
      scf.if %cond {
        %sum = arith.addf %theta, %theta : f64
        scf.yield
      }
      "qpu.return"() : () -> ()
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

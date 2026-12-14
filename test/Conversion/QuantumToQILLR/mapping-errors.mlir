// RUN: quantum-opt %s --convert-quantum-to-qillr --verify-diagnostics -split-input-file


func.func @conditional_order(%condition: i1) {
  %a = "quantum.alloc"() : () -> !quantum.qubit<2>
  %a0, %a1 = "quantum.split"(%a) : (!quantum.qubit<2>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
  // expected-error @+1 {{requires a known, path-independent register mapping}}
  %q = scf.if %condition -> !quantum.qubit<2> {
    scf.yield %a : !quantum.qubit<2>
  } else {
    %m = "quantum.merge"(%a1, %a0) : (!quantum.qubit<1>, !quantum.qubit<1>) -> !quantum.qubit<2>
    scf.yield %m : !quantum.qubit<2>
  }
  return
}


// -----

// expected-error @+1 {{failed to legalize operation 'quantum.gate'}}
"quantum.gate"() <{sym_name = "classical_result", function_type = (f64) -> f64}> ({
^bb0(%angle: f64):
  "quantum.return"(%angle) : (f64) -> ()
}) : () -> ()


// -----

// expected-error @+1 {{failed to legalize operation 'quantum.gate'}}
"quantum.gate"() <{sym_name = "escaping_allocation", function_type = () -> !quantum.qubit<1>}> ({
  %q = "quantum.alloc"() : () -> !quantum.qubit<1>
  "quantum.return"(%q) : (!quantum.qubit<1>) -> ()
}) : () -> ()

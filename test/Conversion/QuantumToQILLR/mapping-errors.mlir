// RUN: quantum-opt %s --convert-quantum-to-qillr --verify-diagnostics -split-input-file

// Unsupported calling conventions fail pattern matching and therefore legalization.

"quantum.gate"() <{sym_name = "identity", function_type = (!quantum.qubit<1>) -> !quantum.qubit<1>}> ({
^bb0(%q: !quantum.qubit<1>):
  "quantum.return"(%q) : (!quantum.qubit<1>) -> ()
}) : () -> ()
func.func @selected_argument() {
  %a = "quantum.alloc"() : () -> !quantum.qubit<2>
  %a0, %a1 = "quantum.split"(%a) : (!quantum.qubit<2>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
  // expected-error @+1 {{failed to legalize operation 'quantum.call'}}
  %r = "quantum.call"(%a1) <{callee = @identity}> : (!quantum.qubit<1>) -> !quantum.qubit<1>
  return
}

// -----
"quantum.gate"() <{sym_name = "identity", function_type = (!quantum.qubit<2>) -> !quantum.qubit<2>}> ({
^bb0(%q: !quantum.qubit<2>):
  "quantum.return"(%q) : (!quantum.qubit<2>) -> ()
}) : () -> ()
func.func @concatenated_argument() {
  %a = "quantum.alloc"() : () -> !quantum.qubit<1>
  %b = "quantum.alloc"() : () -> !quantum.qubit<1>
  %m = "quantum.merge"(%a, %b) : (!quantum.qubit<1>, !quantum.qubit<1>) -> !quantum.qubit<2>
  // expected-error @+1 {{failed to legalize operation 'quantum.call'}}
  %r = "quantum.call"(%m) <{callee = @identity}> : (!quantum.qubit<2>) -> !quantum.qubit<2>
  return
}

// -----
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

// -----
func.func @selected_result(%q: !quantum.qubit<4>) -> !quantum.qubit<2> {
  %head, %tail = "quantum.split"(%q) : (!quantum.qubit<4>) -> (!quantum.qubit<2>, !quantum.qubit<2>)
  // expected-error @+1 {{failed to legalize operation 'func.return'}}
  return %tail : !quantum.qubit<2>
}

// -----
func.func @identity(%q: !quantum.qubit<1>) -> !quantum.qubit<1> {
  return %q : !quantum.qubit<1>
}
func.func @selected_function_argument() {
  %q = "quantum.alloc"() : () -> !quantum.qubit<2>
  %head, %tail = "quantum.split"(%q) : (!quantum.qubit<2>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
  // expected-error @+1 {{failed to legalize operation 'func.call'}}
  %r = func.call @identity(%tail) : (!quantum.qubit<1>) -> !quantum.qubit<1>
  return
}

// -----
func.func @reordered_result(%q: !quantum.qubit<2>) -> !quantum.qubit<2> {
  %head, %tail = "quantum.split"(%q) : (!quantum.qubit<2>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
  %r = "quantum.merge"(%tail, %head) : (!quantum.qubit<1>, !quantum.qubit<1>) -> !quantum.qubit<2>
  // expected-error @+1 {{failed to legalize operation 'func.return'}}
  return %r : !quantum.qubit<2>
}

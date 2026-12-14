// RUN: quantum-opt %s --split-input-file --verify-diagnostics

func.func @old_name(%q: !qillr.qreg<4>) {
  // expected-error @+1 {{custom op 'qillr.deallocate' is unknown}}
  qillr.deallocate %q : !qillr.qreg<4>
  return
}

// -----
func.func @old_selection(%q: !qillr.qreg<4>) {
  %one = qillr.subview %q[1] : !qillr.qreg<4> -> !qillr.qreg<1>
  // expected-error @+1 {{expected ':'}}
  qillr.dealloc %q selection %one : !qillr.qreg<1> : !qillr.qreg<4>
  return
}

// -----
func.func @old_quantum_name(%q: !quantum.qubit<4>) {
  // expected-error @+1 {{custom op 'quantum.deallocate' is unknown}}
  quantum.deallocate %q : !quantum.qubit<4>
  return
}

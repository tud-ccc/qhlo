// RUN: quantum-opt %s --split-input-file --verify-diagnostics

func.func @indexed(%q: !qillr.qreg<4>) {
  // expected-error @+1 {{expected ':'}}
  qillr.H %q[0] : !qillr.qreg<4>
  return
}

// -----
func.func @ranged(%q: !qillr.qreg<4>) {
  // expected-error @+1 {{expected ':'}}
  qillr.H %q[0:2:3] : !qillr.qreg<4>
  return
}

// -----
func.func @grouped(%q: !qillr.qreg<4>) {
  // expected-error @+1 {{expected SSA operand}}
  qillr.H (%q, %q) : !qillr.qreg<4>, !qillr.qreg<4>
  return
}

// -----
qillr.gate @one(!qillr.qreg<1>)
func.func @indexed_call(%q: !qillr.qreg<4>) {
  // expected-error @+1 {{expected ')'}}
  qillr.call @one(%q[0]) : (!qillr.qreg<4>) -> ()
  return
}

// -----
// expected-error @+1 {{dialect 'qillr' provides no attribute parsing hook}}
#old = #qillr.range<start = 0, stop = 1, stride = 1>

// -----
func.func @old_properties(%q: !qillr.qreg<4>) {
  // expected-error @+1 {{invalid properties}}
  "qillr.H"(%q) <{inputAccesses = [0 : index]}> : (!qillr.qreg<4>) -> ()
  return
}

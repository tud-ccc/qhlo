// RUN: quantum-opt %s --split-input-file --verify-diagnostics

func.func @quantum_alias_duplicates(%q: !qillr.qreg<8>) {
  %even = qillr.subview %q[0] [6] [2] : !qillr.qreg<8> -> !qillr.qreg<4>
  %reverse = qillr.subview %q[6] [0] [-2] : !qillr.qreg<8> -> !qillr.qreg<4>
  %a = qillr.subview %even[2] : !qillr.qreg<4> -> !qillr.qreg<1>
  %b = qillr.subview %reverse[1] : !qillr.qreg<4> -> !qillr.qreg<1>
  // expected-error @+1 {{concatenation contains duplicate storage locations}}
  %both = qillr.concat %a, %b : (!qillr.qreg<1>, !qillr.qreg<1>) -> !qillr.qreg<2>
  return
}


// -----
// Unknown external aliases remain legal; verification does not prove them disjoint.
func.func @external(%a: !qillr.qreg<2>, %b: !qillr.qreg<2>) {
  %both = qillr.concat %a, %b : (!qillr.qreg<2>, !qillr.qreg<2>) -> !qillr.qreg<4>
  qillr.H %both : !qillr.qreg<4>
  return
}

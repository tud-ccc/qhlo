// RUN: quantum-opt %s -split-input-file -convert-scf-to-rvsdg | FileCheck %s

// CHECK-LABEL: func.func @if_to_rvsdg_gamma_qillr(
// CHECK-SAME: %[[B:.*]]: i1) -> !qillr.qreg<1>
func.func @if_to_rvsdg_gamma_qillr(%b : i1) -> (!qillr.qreg<1>) {
  // CHECK: %[[Q:.*]] = "qillr.alloc"() : () -> !qillr.qreg<1>
  %q = "qillr.alloc"() : () -> (!qillr.qreg<1>)
  // CHECK-DAG: %[[PRED:.*]] = rvsdg.match(%[[B]] : i1) [#rvsdg.matchRule<1 -> 0>, #rvsdg.matchRule<0 -> 1>] -> <2>
  // CHECK-DAG: %[[QR:.*]] = rvsdg.gamma(%[[PRED]] : <2>) (%[[Q]]: !qillr.qreg<1>) : [
  // CHECK-NEXT:   (%[[Q1:.*]]: !qillr.qreg<1>): {
  scf.if %b {
    // CHECK:         "qillr.H"(%[[Q1]]) <{index = [0]}> : (!qillr.qreg<1>) -> ()
    "qillr.H" (%q) <{index = [0]}> : (!qillr.qreg<1>) -> ()
    // CHECK:         rvsdg.yield (%[[Q1]]: !qillr.qreg<1>)
    // CHECK-NEXT:   },
  }
  // CHECK-NEXT:   (%[[Q2:.*]]: !qillr.qreg<1>): {
  // CHECK-NEXT:     rvsdg.yield (%[[Q2]]: !qillr.qreg<1>)
  // CHECK-NEXT:   }
  // CHECK-NEXT: ] -> !qillr.qreg<1>
  // CHECK: return %[[QR]]
  return %q : !qillr.qreg<1>
}

// -----

// RUN: quantum-opt %s --convert-quantum-to-qillr | FileCheck %s

// CHECK-LABEL: func.func @regions(
// CHECK: %[[A:.*]] = qillr.alloc : !qillr.qreg<2>
// CHECK: %[[B:.*]] = qillr.alloc : !qillr.qreg<2>
// CHECK: %[[IF:.*]]:2 = scf.if {{.*}} -> (!qillr.qreg<2>, !qillr.qreg<2>) {
// CHECK: %[[HREF:.*]] = qillr.concat %[[A]], %[[B]] : (!qillr.qreg<2>, !qillr.qreg<2>) -> !qillr.qreg<4>
// CHECK: qillr.H %[[HREF]] : !qillr.qreg<4>
// CHECK: scf.yield %[[A]], %[[B]] : !qillr.qreg<2>, !qillr.qreg<2>
// CHECK: %[[ZREF:.*]] = qillr.concat %[[A]], %[[B]] : (!qillr.qreg<2>, !qillr.qreg<2>) -> !qillr.qreg<4>
// CHECK: qillr.Z %[[ZREF]] : !qillr.qreg<4>
// CHECK: %[[FOR:.*]]:2 = scf.for {{.*}} iter_args(%[[X:.*]] = %[[IF]]#0, %[[Y:.*]] = %[[IF]]#1)
// CHECK: %[[BODYREF:.*]] = qillr.concat %[[X]], %[[Y]] : (!qillr.qreg<2>, !qillr.qreg<2>) -> !qillr.qreg<4>
// CHECK: qillr.H %[[BODYREF]] : !qillr.qreg<4>
// CHECK: scf.yield %[[X]], %[[Y]]
// CHECK: qillr.dealloc %[[FOR]]#0 : !qillr.qreg<2>
// CHECK: qillr.dealloc %[[FOR]]#1 : !qillr.qreg<2>

func.func @regions(%cond: i1, %lb: index, %ub: index, %step: index) {
  %a = "quantum.alloc"() : () -> !quantum.qubit<2>
  %b = "quantum.alloc"() : () -> !quantum.qubit<2>
  %m = "quantum.merge"(%a, %b) : (!quantum.qubit<2>, !quantum.qubit<2>) -> !quantum.qubit<4>
  %s = scf.if %cond -> !quantum.qubit<4> {
    %h = "quantum.H"(%m) : (!quantum.qubit<4>) -> !quantum.qubit<4>
    scf.yield %h : !quantum.qubit<4>
  } else {
    %z = "quantum.Z"(%m) : (!quantum.qubit<4>) -> !quantum.qubit<4>
    scf.yield %z : !quantum.qubit<4>
  }
  %f = scf.for %i = %lb to %ub step %step iter_args(%q = %s) -> !quantum.qubit<4> {
    %h = "quantum.H"(%q) : (!quantum.qubit<4>) -> !quantum.qubit<4>
    scf.yield %h : !quantum.qubit<4>
  }
  "quantum.dealloc"(%f) : (!quantum.qubit<4>) -> ()
  return
}

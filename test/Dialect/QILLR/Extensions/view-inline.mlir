// RUN: quantum-opt %s --inline | FileCheck %s

qillr.gate @flip(%q: !qillr.qreg<1>) {
  qillr.X %q : !qillr.qreg<1>
  qillr.return
}

// CHECK-LABEL: func.func @view_call(
func.func @view_call(%q: !qillr.qreg<4>) {
  // CHECK: %[[ONE:.*]] = qillr.subview %{{.*}}[2] : !qillr.qreg<4> -> !qillr.qreg<1>
  %one = qillr.subview %q[2] : !qillr.qreg<4> -> !qillr.qreg<1>
  // CHECK-NEXT: qillr.X %[[ONE]] : !qillr.qreg<1>
  // CHECK-NOT: qillr.call
  qillr.call @flip(%one) : (!qillr.qreg<1>) -> ()
  return
}

qillr.gate @scratch(%q: !qillr.qreg<1>) {
  %scratch = qillr.alloc : !qillr.qreg<1>
  qillr.X %q : !qillr.qreg<1>
  qillr.dealloc %scratch : !qillr.qreg<1>
  qillr.return
}

// Calls involving ownership effects are conservatively retained with view actuals.
// CHECK-LABEL: func.func @ownership_call(
func.func @ownership_call(%q: !qillr.qreg<4>) {
  %one = qillr.subview %q[2] : !qillr.qreg<4> -> !qillr.qreg<1>
  // CHECK: qillr.call @scratch(%{{.*}}) : (!qillr.qreg<1>) -> ()
  qillr.call @scratch(%one) : (!qillr.qreg<1>) -> ()
  return
}

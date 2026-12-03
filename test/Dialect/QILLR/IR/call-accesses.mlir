// RUN: quantum-opt %s | FileCheck %s
// RUN: quantum-opt %s | quantum-opt | FileCheck %s
// RUN: quantum-opt %s --inline | FileCheck %s --check-prefix=INLINE

// CHECK-LABEL: qillr.gate @foo(
// CHECK-SAME: %[[ANGLE:.*]]: f64, %[[Q:.*]]: !qillr.qreg<1>) {
// CHECK-NEXT: qillr.Rz(%[[ANGLE]]) %[[Q]] : !qillr.qreg<1>
// CHECK-NEXT: qillr.return
// INLINE-LABEL: qillr.gate @foo(
qillr.gate @foo(%angle: f64, %q: !qillr.qreg<1>) {
  qillr.Rz(%angle) %q : !qillr.qreg<1>
  qillr.return
}

qillr.gate @pair(%q: !qillr.qreg<2>) {
  qillr.X %q : !qillr.qreg<2>
  qillr.return
}

// CHECK-LABEL: func.func @selected(
// CHECK-SAME: %[[ANGLE:.*]]: f64, %[[A:.*]]: !qillr.qreg<5>, %[[B:.*]]: !qillr.qreg<10>) {
// CHECK-NEXT: qillr.call @foo(%[[ANGLE]], %[[A]][1]) : (f64, !qillr.qreg<5>) -> ()
// CHECK-NEXT: qillr.call @foo(%[[ANGLE]], %[[B]][5]) : (f64, !qillr.qreg<10>) -> ()
// CHECK-NEXT: qillr.call @pair(%[[B]][1:2:3]) : (!qillr.qreg<10>) -> ()
// CHECK-NEXT: qillr.call @pair(%[[B]][7:-2:5]) : (!qillr.qreg<10>) -> ()
// INLINE-LABEL: func.func @selected(
// INLINE-SAME: %[[ANGLE:.*]]: f64, %[[A:.*]]: !qillr.qreg<5>, %[[B:.*]]: !qillr.qreg<10>) {
// INLINE-NEXT: qillr.call @foo(%[[ANGLE]], %[[A]][1]) : (f64, !qillr.qreg<5>) -> ()
// INLINE-NEXT: qillr.call @foo(%[[ANGLE]], %[[B]][5]) : (f64, !qillr.qreg<10>) -> ()
func.func @selected(%angle: f64, %a: !qillr.qreg<5>, %b: !qillr.qreg<10>) {
  qillr.call @foo(%angle, %a[1]) : (f64, !qillr.qreg<5>) -> ()
  qillr.call @foo(%angle, %b[5]) : (f64, !qillr.qreg<10>) -> ()
  qillr.call @pair(%b[1:2:3]) : (!qillr.qreg<10>) -> ()
  qillr.call @pair(%b[7:-2:5]) : (!qillr.qreg<10>) -> ()
  return
}

qillr.gate @empty() {
  qillr.return
}

// CHECK-LABEL: func.func @empty_call() {
// CHECK-NEXT: qillr.call @empty() : () -> ()
func.func @empty_call() {
  qillr.call @empty() : () -> ()
  return
}

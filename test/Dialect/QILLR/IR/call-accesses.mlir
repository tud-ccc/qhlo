// RUN: quantum-opt %s | FileCheck %s
// RUN: quantum-opt %s | quantum-opt | FileCheck %s
// RUN: quantum-opt %s --inline | FileCheck %s --check-prefix=INLINE

qillr.gate @foo(%angle: f64, %q: !qillr.qreg<1>) {
  qillr.Rz(%angle) %q : !qillr.qreg<1>
  qillr.return
}
qillr.gate @pair(%q: !qillr.qreg<2>) {
  qillr.X %q : !qillr.qreg<2>
  qillr.return
}

// CHECK-LABEL: func.func @selected(
// INLINE-LABEL: func.func @selected(
func.func @selected(%angle: f64, %a: !qillr.qreg<5>, %b: !qillr.qreg<10>) {
  // CHECK: %[[ONE:.*]] = qillr.subview %{{.*}}[1] : !qillr.qreg<5> -> !qillr.qreg<1>
  // INLINE: %[[ONE:.*]] = qillr.subview %{{.*}}[1] : !qillr.qreg<5> -> !qillr.qreg<1>
  %one = qillr.subview %a[1] : !qillr.qreg<5> -> !qillr.qreg<1>
  // CHECK: qillr.call @foo(%{{.*}}, %[[ONE]]) : (f64, !qillr.qreg<1>) -> ()
  // INLINE: qillr.Rz(%{{.*}}) %[[ONE]] : !qillr.qreg<1>
  qillr.call @foo(%angle, %one) : (f64, !qillr.qreg<1>) -> ()
  // CHECK: %[[PAIR:.*]] = qillr.subview %{{.*}}[7] [5] [-2] : !qillr.qreg<10> -> !qillr.qreg<2>
  // INLINE: %[[PAIR:.*]] = qillr.subview %{{.*}}[7] [5] [-2] : !qillr.qreg<10> -> !qillr.qreg<2>
  %pair = qillr.subview %b[7] [5] [-2] : !qillr.qreg<10> -> !qillr.qreg<2>
  // CHECK: qillr.call @pair(%[[PAIR]]) : (!qillr.qreg<2>) -> ()
  // INLINE: qillr.X %[[PAIR]] : !qillr.qreg<2>
  qillr.call @pair(%pair) : (!qillr.qreg<2>) -> ()
  // CHECK: %[[SECOND:.*]] = qillr.subview %{{.*}}[0] : !qillr.qreg<10> -> !qillr.qreg<1>
  %second = qillr.subview %b[0] : !qillr.qreg<10> -> !qillr.qreg<1>
  // CHECK: %[[BOTH:.*]] = qillr.concat %[[ONE]], %[[SECOND]] : (!qillr.qreg<1>, !qillr.qreg<1>) -> !qillr.qreg<2>
  // INLINE: %[[BOTH:.*]] = qillr.concat %[[ONE]], %{{.*}} : (!qillr.qreg<1>, !qillr.qreg<1>) -> !qillr.qreg<2>
  %both = qillr.concat %one, %second : (!qillr.qreg<1>, !qillr.qreg<1>) -> !qillr.qreg<2>
  // CHECK: qillr.call @pair(%[[BOTH]]) : (!qillr.qreg<2>) -> ()
  // INLINE: qillr.X %[[BOTH]] : !qillr.qreg<2>
  qillr.call @pair(%both) : (!qillr.qreg<2>) -> ()
  return
}
qillr.gate @empty() { qillr.return }
// CHECK-LABEL: func.func @empty_call()
func.func @empty_call() {
  // CHECK: qillr.call @empty() : () -> ()
  qillr.call @empty() : () -> ()
  return
}

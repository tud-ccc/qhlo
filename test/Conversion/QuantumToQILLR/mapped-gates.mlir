// RUN: quantum-opt %s --convert-quantum-to-qillr | FileCheck %s
// RUN: quantum-opt %s --convert-quantum-to-qillr --canonicalize | FileCheck %s

// CHECK-LABEL: qillr.gate @reverse(
// CHECK-SAME: %[[ANGLE:.*]]: f64, %[[Q:.*]]: !qillr.qreg<2>) {
// CHECK: qillr.Rz(%[[ANGLE]]) %[[Q]] : !qillr.qreg<2>
// CHECK-NEXT: qillr.return
"quantum.gate"() <{sym_name = "reverse", function_type = (f64, !quantum.qubit<2>) -> !quantum.qubit<2>}> ({
^bb0(%angle: f64, %q: !quantum.qubit<2>):
  %r = "quantum.Rz"(%q, %angle) : (!quantum.qubit<2>, f64) -> !quantum.qubit<2>
  %a, %b = "quantum.split"(%r) : (!quantum.qubit<2>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
  %m = "quantum.merge"(%b, %a) : (!quantum.qubit<1>, !quantum.qubit<1>) -> !quantum.qubit<2>
  "quantum.return"(%m) : (!quantum.qubit<2>) -> ()
}) : () -> ()

// CHECK-LABEL: qillr.gate @outer(
// CHECK-SAME: %[[ANGLE:.*]]: f64, %[[Q:.*]]: !qillr.qreg<2>) {
// CHECK: qillr.call @reverse(%[[ANGLE]], %[[Q]]) : (f64, !qillr.qreg<2>) -> ()
// CHECK-NEXT: qillr.return
"quantum.gate"() <{sym_name = "outer", function_type = (f64, !quantum.qubit<2>) -> !quantum.qubit<2>}> ({
^bb0(%angle: f64, %q: !quantum.qubit<2>):
  %r = "quantum.call"(%angle, %q) <{callee = @reverse}> : (f64, !quantum.qubit<2>) -> !quantum.qubit<2>
  "quantum.return"(%r) : (!quantum.qubit<2>) -> ()
}) : () -> ()

// CHECK-LABEL: qillr.gate @merge(
// CHECK-SAME: %[[A:.*]]: !qillr.qreg<2>, %[[B:.*]]: !qillr.qreg<2>) {
// CHECK: %[[JOINED:.*]] = qillr.concat %[[B]], %[[A]] : (!qillr.qreg<2>, !qillr.qreg<2>) -> !qillr.qreg<4>
// CHECK: qillr.X %[[JOINED]] : !qillr.qreg<4>
// CHECK-NEXT: qillr.return
"quantum.gate"() <{sym_name = "merge", function_type = (!quantum.qubit<2>, !quantum.qubit<2>) -> !quantum.qubit<4>}> ({
^bb0(%a: !quantum.qubit<2>, %b: !quantum.qubit<2>):
  %m = "quantum.merge"(%b, %a) : (!quantum.qubit<2>, !quantum.qubit<2>) -> !quantum.qubit<4>
  %x = "quantum.X"(%m) : (!quantum.qubit<4>) -> !quantum.qubit<4>
  "quantum.return"(%x) : (!quantum.qubit<4>) -> ()
}) : () -> ()

// CHECK-LABEL: func.func @main(
// CHECK-SAME: %[[ANGLE:.*]]: f64) {
// CHECK: %[[A:.*]] = qillr.alloc : !qillr.qreg<2>
// CHECK: %[[B:.*]] = qillr.alloc : !qillr.qreg<2>
// CHECK: qillr.call @outer(%[[ANGLE]], %[[A]]) : (f64, !qillr.qreg<2>) -> ()
// CHECK: %[[REF1:.*]] = qillr.subview %[[A]][1] [0] [-1] : !qillr.qreg<2> -> !qillr.qreg<2>
// CHECK: qillr.H %[[REF1]]
// CHECK: qillr.call @merge(%[[A]], %[[B]]) : (!qillr.qreg<2>, !qillr.qreg<2>) -> ()
// CHECK: %[[JOIN2:.*]] = qillr.concat %[[B]], %[[A]] : (!qillr.qreg<2>, !qillr.qreg<2>) -> !qillr.qreg<4>
// CHECK: qillr.H %[[JOIN2]]
func.func @main(%angle: f64) {
  %a = "quantum.alloc"() : () -> !quantum.qubit<2>
  %b = "quantum.alloc"() : () -> !quantum.qubit<2>
  %r = "quantum.call"(%angle, %a) <{callee = @outer}> : (f64, !quantum.qubit<2>) -> !quantum.qubit<2>
  %h = "quantum.H"(%r) : (!quantum.qubit<2>) -> !quantum.qubit<2>
  %a1, %a0 = "quantum.split"(%h) : (!quantum.qubit<2>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
  %whole = "quantum.merge"(%a0, %a1) : (!quantum.qubit<1>, !quantum.qubit<1>) -> !quantum.qubit<2>
  %m = "quantum.call"(%whole, %b) <{callee = @merge}> : (!quantum.qubit<2>, !quantum.qubit<2>) -> !quantum.qubit<4>
  %x = "quantum.H"(%m) : (!quantum.qubit<4>) -> !quantum.qubit<4>
  return
}

// CHECK-LABEL: qillr.gate @conditional(
// CHECK-SAME: %[[COND:.*]]: i1, %[[Q:.*]]: !qillr.qreg<2>) {
// CHECK: cf.cond_br %[[COND]]
// CHECK: qillr.H %[[Q]] : !qillr.qreg<2>
// CHECK-NEXT: qillr.return
// CHECK: qillr.Z %[[Q]] : !qillr.qreg<2>
// CHECK-NEXT: qillr.return
"quantum.gate"() <{sym_name = "conditional", function_type = (i1, !quantum.qubit<2>) -> !quantum.qubit<2>}> ({
^bb0(%condition: i1, %q: !quantum.qubit<2>):
  cf.cond_br %condition, ^left, ^right
^left:
  %h = "quantum.H"(%q) : (!quantum.qubit<2>) -> !quantum.qubit<2>
  "quantum.return"(%h) : (!quantum.qubit<2>) -> ()
^right:
  %z = "quantum.Z"(%q) : (!quantum.qubit<2>) -> !quantum.qubit<2>
  "quantum.return"(%z) : (!quantum.qubit<2>) -> ()
}) : () -> ()

// CHECK-LABEL: func.func @conditional_caller(
// CHECK-SAME: %[[COND:.*]]: i1) {
// CHECK: %[[Q:.*]] = qillr.alloc : !qillr.qreg<2>
// CHECK: qillr.call @conditional(%[[COND]], %[[Q]]) : (i1, !qillr.qreg<2>) -> ()
// CHECK: qillr.dealloc %[[Q]] : !qillr.qreg<2>
func.func @conditional_caller(%condition: i1) {
  %q = "quantum.alloc"() : () -> !quantum.qubit<2>
  %r = "quantum.call"(%condition, %q) <{callee = @conditional}> : (i1, !quantum.qubit<2>) -> !quantum.qubit<2>
  "quantum.dealloc"(%r) : (!quantum.qubit<2>) -> ()
  return
}

// CHECK-LABEL: func.func @identity_function(
// CHECK-SAME: %[[Q:.*]]: !qillr.qreg<2>) -> !qillr.qreg<2> {
// CHECK: return %[[Q]] : !qillr.qreg<2>
func.func @identity_function(%q: !quantum.qubit<2>) -> !quantum.qubit<2> {
  return %q : !quantum.qubit<2>
}

// CHECK-LABEL: func.func @function_caller(
// CHECK: %[[Q:.*]] = qillr.alloc : !qillr.qreg<2>
// CHECK: %[[R:.*]] = call @identity_function(%[[Q]]) : (!qillr.qreg<2>) -> !qillr.qreg<2>
// CHECK: qillr.H %[[Q]] : !qillr.qreg<2>
func.func @function_caller() {
  %q = "quantum.alloc"() : () -> !quantum.qubit<2>
  %r = func.call @identity_function(%q) : (!quantum.qubit<2>) -> !quantum.qubit<2>
  %h = "quantum.H"(%r) : (!quantum.qubit<2>) -> !quantum.qubit<2>
  return
}

// CHECK-LABEL: qillr.gate @external(!qillr.qreg<3>)
"quantum.gate"() <{sym_name = "external", function_type = (!quantum.qubit<3>) -> !quantum.qubit<3>}> ({
}) : () -> ()

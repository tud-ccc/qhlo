// RUN: quantum-opt %s --convert-quantum-to-qillr | FileCheck %s
// RUN: quantum-opt %s --convert-quantum-to-qillr --canonicalize | FileCheck %s
// RUN: quantum-opt %s --convert-quantum-to-qillr | quantum-opt | FileCheck %s

// One shared definition accepts selected qubits from different backing extents.
// CHECK-LABEL: qillr.gate @foo(
// CHECK-SAME: %[[ANGLE:.*]]: f64, %[[FORMAL:.*]]: !qillr.qreg<1>) {
// CHECK-NEXT: qillr.Rz(%[[ANGLE]]) %[[FORMAL]][0] : !qillr.qreg<1>
// CHECK-NEXT: qillr.return
"quantum.gate"() <{sym_name = "foo", function_type = (f64, !quantum.qubit<1>) -> !quantum.qubit<1>}> ({
^bb0(%angle: f64, %q: !quantum.qubit<1>):
  %r = "quantum.Rz"(%q, %angle) : (!quantum.qubit<1>, f64) -> !quantum.qubit<1>
  "quantum.return"(%r) : (!quantum.qubit<1>) -> ()
}) : () -> ()

// CHECK-LABEL: func.func @selected_calls(
// CHECK-SAME: %[[ANGLE:.*]]: f64) {
// CHECK-NEXT: %[[A:.*]] = qillr.alloc : !qillr.qreg<5>
// CHECK-NEXT: %[[B:.*]] = qillr.alloc : !qillr.qreg<10>
// CHECK-NEXT: qillr.call @foo(%[[ANGLE]], %[[A]][1]) : (f64, !qillr.qreg<5>) -> ()
// CHECK-NEXT: qillr.H %[[A]][1] : !qillr.qreg<5>
// CHECK-NEXT: qillr.call @foo(%[[ANGLE]], %[[B]][5]) : (f64, !qillr.qreg<10>) -> ()
// CHECK-NEXT: qillr.X %[[B]][5] : !qillr.qreg<10>
func.func @selected_calls(%angle: f64) {
  %a = "quantum.alloc"() : () -> !quantum.qubit<5>
  %b = "quantum.alloc"() : () -> !quantum.qubit<10>
  %a0, %a1, %arest = "quantum.split"(%a) : (!quantum.qubit<5>) -> (!quantum.qubit<1>, !quantum.qubit<1>, !quantum.qubit<3>)
  %bhead, %b5, %btail = "quantum.split"(%b) : (!quantum.qubit<10>) -> (!quantum.qubit<5>, !quantum.qubit<1>, !quantum.qubit<4>)
  %r = "quantum.call"(%angle, %a1) <{callee = @foo}> : (f64, !quantum.qubit<1>) -> !quantum.qubit<1>
  %h = "quantum.H"(%r) : (!quantum.qubit<1>) -> !quantum.qubit<1>
  %s = "quantum.call"(%angle, %b5) <{callee = @foo}> : (f64, !quantum.qubit<1>) -> !quantum.qubit<1>
  %x = "quantum.X"(%s) : (!quantum.qubit<1>) -> !quantum.qubit<1>
  return
}

// Formal accesses stay relative to the selected argument at nested calls.
// CHECK-LABEL: qillr.gate @outer_selected(
// CHECK-SAME: %[[ANGLE:.*]]: f64, %[[FORMAL:.*]]: !qillr.qreg<2>) {
// CHECK-NEXT: qillr.call @foo(%[[ANGLE]], %[[FORMAL]][1]) : (f64, !qillr.qreg<2>) -> ()
// CHECK-NEXT: qillr.return
"quantum.gate"() <{sym_name = "outer_selected", function_type = (f64, !quantum.qubit<2>) -> !quantum.qubit<2>}> ({
^bb0(%angle: f64, %q: !quantum.qubit<2>):
  %lo, %hi = "quantum.split"(%q) : (!quantum.qubit<2>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
  %r = "quantum.call"(%angle, %hi) <{callee = @foo}> : (f64, !quantum.qubit<1>) -> !quantum.qubit<1>
  %joined = "quantum.merge"(%r, %lo) : (!quantum.qubit<1>, !quantum.qubit<1>) -> !quantum.qubit<2>
  "quantum.return"(%joined) : (!quantum.qubit<2>) -> ()
}) : () -> ()

// CHECK-LABEL: func.func @nested_selection(
// CHECK-SAME: %[[ANGLE:.*]]: f64) {
// CHECK-NEXT: %[[Q:.*]] = qillr.alloc : !qillr.qreg<8>
// CHECK-NEXT: qillr.call @outer_selected(%[[ANGLE]], %[[Q]][3:1:4]) : (f64, !qillr.qreg<8>) -> ()
// CHECK-NEXT: qillr.H %[[Q]][4:-1:3] : !qillr.qreg<8>
func.func @nested_selection(%angle: f64) {
  %q = "quantum.alloc"() : () -> !quantum.qubit<8>
  %head, %middle, %tail = "quantum.split"(%q) : (!quantum.qubit<8>) -> (!quantum.qubit<3>, !quantum.qubit<2>, !quantum.qubit<3>)
  %r = "quantum.call"(%angle, %middle) <{callee = @outer_selected}> : (f64, !quantum.qubit<2>) -> !quantum.qubit<2>
  %h = "quantum.H"(%r) : (!quantum.qubit<2>) -> !quantum.qubit<2>
  return
}

// Two logical arguments can select distinct qubits from the same backing register.
// CHECK-LABEL: qillr.gate @two(
// CHECK-SAME: %[[A:.*]]: !qillr.qreg<1>, %[[B:.*]]: !qillr.qreg<1>) {
// CHECK-NEXT: qillr.CNOT %[[A]][0], %[[B]][0] : !qillr.qreg<1>, !qillr.qreg<1>
// CHECK-NEXT: qillr.return
"quantum.gate"() <{sym_name = "two", function_type = (!quantum.qubit<1>, !quantum.qubit<1>) -> (!quantum.qubit<1>, !quantum.qubit<1>)}> ({
^bb0(%a: !quantum.qubit<1>, %b: !quantum.qubit<1>):
  %ar, %br = "quantum.CNOT"(%a, %b) : (!quantum.qubit<1>, !quantum.qubit<1>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
  "quantum.return"(%br, %ar) : (!quantum.qubit<1>, !quantum.qubit<1>) -> ()
}) : () -> ()

// CHECK-LABEL: func.func @shared_backing() {
// CHECK-NEXT: %[[Q:.*]] = qillr.alloc : !qillr.qreg<4>
// CHECK-NEXT: qillr.call @two(%[[Q]][0], %[[Q]][3]) : (!qillr.qreg<4>, !qillr.qreg<4>) -> ()
// CHECK-NEXT: qillr.H %[[Q]][3] : !qillr.qreg<4>
// CHECK-NEXT: qillr.X %[[Q]][0] : !qillr.qreg<4>
func.func @shared_backing() {
  %q = "quantum.alloc"() : () -> !quantum.qubit<4>
  %lo, %middle, %hi = "quantum.split"(%q) : (!quantum.qubit<4>) -> (!quantum.qubit<1>, !quantum.qubit<2>, !quantum.qubit<1>)
  %a, %b = "quantum.call"(%lo, %hi) <{callee = @two}> : (!quantum.qubit<1>, !quantum.qubit<1>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
  %h = "quantum.H"(%a) : (!quantum.qubit<1>) -> !quantum.qubit<1>
  %x = "quantum.X"(%b) : (!quantum.qubit<1>) -> !quantum.qubit<1>
  return
}

// A regular strided mapping remains compact at the call boundary.
// CHECK-LABEL: func.func @strided_selection(
// CHECK-SAME: %[[ANGLE:.*]]: f64) {
// CHECK-NEXT: %[[Q:.*]] = qillr.alloc : !qillr.qreg<8>
// CHECK-NEXT: qillr.call @outer_selected(%[[ANGLE]], %[[Q]][1:4:5]) : (f64, !qillr.qreg<8>) -> ()
// CHECK-NEXT: qillr.H %[[Q]][5:-4:1] : !qillr.qreg<8>
func.func @strided_selection(%angle: f64) {
  %q = "quantum.alloc"() : () -> !quantum.qubit<8>
  %head, %q1, %middle, %q5, %tail = "quantum.split"(%q) : (!quantum.qubit<8>) -> (!quantum.qubit<1>, !quantum.qubit<1>, !quantum.qubit<3>, !quantum.qubit<1>, !quantum.qubit<2>)
  %selected = "quantum.merge"(%q1, %q5) : (!quantum.qubit<1>, !quantum.qubit<1>) -> !quantum.qubit<2>
  %r = "quantum.call"(%angle, %selected) <{callee = @outer_selected}> : (f64, !quantum.qubit<2>) -> !quantum.qubit<2>
  %h = "quantum.H"(%r) : (!quantum.qubit<2>) -> !quantum.qubit<2>
  return
}

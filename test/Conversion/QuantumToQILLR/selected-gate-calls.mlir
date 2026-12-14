// RUN: quantum-opt %s --convert-quantum-to-qillr | FileCheck %s
// RUN: quantum-opt %s --convert-quantum-to-qillr --canonicalize | FileCheck %s
// RUN: quantum-opt %s --convert-quantum-to-qillr | quantum-opt | FileCheck %s

// CHECK-LABEL: qillr.gate @foo(
// CHECK-SAME: %[[ANGLE:[^:]+]]: f64, %[[FORMAL:[^:]+]]: !qillr.qreg<1>)
// CHECK-NEXT: qillr.Rz(%[[ANGLE]]) %[[FORMAL]] : !qillr.qreg<1>
// CHECK-LABEL: func.func @selected_calls(
// CHECK-SAME: %[[ANGLE:[^:]+]]: f64)
// CHECK: %[[A:.*]] = qillr.alloc : !qillr.qreg<5>
// CHECK: %[[B:.*]] = qillr.alloc : !qillr.qreg<10>
// CHECK: %[[A1:.*]] = qillr.subview %[[A]][1] : !qillr.qreg<5> -> !qillr.qreg<1>
// CHECK: qillr.call @foo(%[[ANGLE]], %[[A1]]) : (f64, !qillr.qreg<1>) -> ()
// CHECK: %[[A1NEXT:.*]] = qillr.subview %[[A]][1] : !qillr.qreg<5> -> !qillr.qreg<1>
// CHECK: qillr.H %[[A1NEXT]] : !qillr.qreg<1>
// CHECK: %[[B5:.*]] = qillr.subview %[[B]][5] : !qillr.qreg<10> -> !qillr.qreg<1>
// CHECK: qillr.call @foo(%[[ANGLE]], %[[B5]]) : (f64, !qillr.qreg<1>) -> ()
// CHECK: %[[B5NEXT:.*]] = qillr.subview %[[B]][5] : !qillr.qreg<10> -> !qillr.qreg<1>
// CHECK: qillr.X %[[B5NEXT]] : !qillr.qreg<1>
// CHECK-LABEL: qillr.gate @outer_selected(
// CHECK-SAME: %[[ANGLE:[^:]+]]: f64, %[[FORMAL:[^:]+]]: !qillr.qreg<2>)
// CHECK: %[[HI:.*]] = qillr.subview %[[FORMAL]][1] : !qillr.qreg<2> -> !qillr.qreg<1>
// CHECK: qillr.call @foo(%[[ANGLE]], %[[HI]]) : (f64, !qillr.qreg<1>) -> ()
// CHECK-LABEL: func.func @nested_selection(
// CHECK-SAME: %[[ANGLE:[^:]+]]: f64)
// CHECK: %[[Q:.*]] = qillr.alloc : !qillr.qreg<8>
// CHECK: %[[MIDDLE:.*]] = qillr.subview %[[Q]][3] [4] : !qillr.qreg<8> -> !qillr.qreg<2>
// CHECK: qillr.call @outer_selected(%[[ANGLE]], %[[MIDDLE]]) : (f64, !qillr.qreg<2>) -> ()
// CHECK: %[[REVERSED:.*]] = qillr.subview %[[Q]][4] [3] [-1] : !qillr.qreg<8> -> !qillr.qreg<2>
// CHECK: qillr.H %[[REVERSED]] : !qillr.qreg<2>
// CHECK-LABEL: qillr.gate @two(
// CHECK-SAME: %[[A:[^:]+]]: !qillr.qreg<1>, %[[B:[^:]+]]: !qillr.qreg<1>)
// CHECK-NEXT: qillr.CNOT %[[A]], %[[B]] : !qillr.qreg<1>, !qillr.qreg<1>
// CHECK-LABEL: func.func @shared_backing()
// CHECK: %[[Q:.*]] = qillr.alloc : !qillr.qreg<4>
// CHECK: %[[LO:.*]] = qillr.subview %[[Q]][0] : !qillr.qreg<4> -> !qillr.qreg<1>
// CHECK: %[[HI:.*]] = qillr.subview %[[Q]][3] : !qillr.qreg<4> -> !qillr.qreg<1>
// CHECK: qillr.call @two(%[[LO]], %[[HI]]) : (!qillr.qreg<1>, !qillr.qreg<1>) -> ()
// CHECK: %[[HIRETURN:.*]] = qillr.subview %[[Q]][3] : !qillr.qreg<4> -> !qillr.qreg<1>
// CHECK: qillr.H %[[HIRETURN]] : !qillr.qreg<1>
// CHECK: %[[LORETURN:.*]] = qillr.subview %[[Q]][0] : !qillr.qreg<4> -> !qillr.qreg<1>
// CHECK: qillr.X %[[LORETURN]] : !qillr.qreg<1>
// CHECK-LABEL: func.func @strided_selection(
// CHECK-SAME: %[[ANGLE:[^:]+]]: f64)
// CHECK: %[[Q:.*]] = qillr.alloc : !qillr.qreg<8>
// CHECK: %[[ODD:.*]] = qillr.subview %[[Q]][1] [5] [4] : !qillr.qreg<8> -> !qillr.qreg<2>
// CHECK: qillr.call @outer_selected(%[[ANGLE]], %[[ODD]]) : (f64, !qillr.qreg<2>) -> ()
// CHECK: %[[REVERSED:.*]] = qillr.subview %[[Q]][5] [1] [-4] : !qillr.qreg<8> -> !qillr.qreg<2>
// CHECK: qillr.H %[[REVERSED]] : !qillr.qreg<2>


// One shared definition accepts selected qubits from different backing extents.
"quantum.gate"() <{sym_name = "foo", function_type = (f64, !quantum.qubit<1>) -> !quantum.qubit<1>}> ({
^bb0(%angle: f64, %q: !quantum.qubit<1>):
  %r = "quantum.Rz"(%q, %angle) : (!quantum.qubit<1>, f64) -> !quantum.qubit<1>
  "quantum.return"(%r) : (!quantum.qubit<1>) -> ()
}) : () -> ()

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
"quantum.gate"() <{sym_name = "outer_selected", function_type = (f64, !quantum.qubit<2>) -> !quantum.qubit<2>}> ({
^bb0(%angle: f64, %q: !quantum.qubit<2>):
  %lo, %hi = "quantum.split"(%q) : (!quantum.qubit<2>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
  %r = "quantum.call"(%angle, %hi) <{callee = @foo}> : (f64, !quantum.qubit<1>) -> !quantum.qubit<1>
  %joined = "quantum.merge"(%r, %lo) : (!quantum.qubit<1>, !quantum.qubit<1>) -> !quantum.qubit<2>
  "quantum.return"(%joined) : (!quantum.qubit<2>) -> ()
}) : () -> ()

func.func @nested_selection(%angle: f64) {
  %q = "quantum.alloc"() : () -> !quantum.qubit<8>
  %head, %middle, %tail = "quantum.split"(%q) : (!quantum.qubit<8>) -> (!quantum.qubit<3>, !quantum.qubit<2>, !quantum.qubit<3>)
  %r = "quantum.call"(%angle, %middle) <{callee = @outer_selected}> : (f64, !quantum.qubit<2>) -> !quantum.qubit<2>
  %h = "quantum.H"(%r) : (!quantum.qubit<2>) -> !quantum.qubit<2>
  return
}

// Two logical arguments can select distinct qubits from the same backing register.
"quantum.gate"() <{sym_name = "two", function_type = (!quantum.qubit<1>, !quantum.qubit<1>) -> (!quantum.qubit<1>, !quantum.qubit<1>)}> ({
^bb0(%a: !quantum.qubit<1>, %b: !quantum.qubit<1>):
  %ar, %br = "quantum.CNOT"(%a, %b) : (!quantum.qubit<1>, !quantum.qubit<1>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
  "quantum.return"(%br, %ar) : (!quantum.qubit<1>, !quantum.qubit<1>) -> ()
}) : () -> ()

func.func @shared_backing() {
  %q = "quantum.alloc"() : () -> !quantum.qubit<4>
  %lo, %middle, %hi = "quantum.split"(%q) : (!quantum.qubit<4>) -> (!quantum.qubit<1>, !quantum.qubit<2>, !quantum.qubit<1>)
  %a, %b = "quantum.call"(%lo, %hi) <{callee = @two}> : (!quantum.qubit<1>, !quantum.qubit<1>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
  %h = "quantum.H"(%a) : (!quantum.qubit<1>) -> !quantum.qubit<1>
  %x = "quantum.X"(%b) : (!quantum.qubit<1>) -> !quantum.qubit<1>
  return
}

// A regular strided mapping remains compact at the call boundary.
func.func @strided_selection(%angle: f64) {
  %q = "quantum.alloc"() : () -> !quantum.qubit<8>
  %head, %q1, %middle, %q5, %tail = "quantum.split"(%q) : (!quantum.qubit<8>) -> (!quantum.qubit<1>, !quantum.qubit<1>, !quantum.qubit<3>, !quantum.qubit<1>, !quantum.qubit<2>)
  %selected = "quantum.merge"(%q1, %q5) : (!quantum.qubit<1>, !quantum.qubit<1>) -> !quantum.qubit<2>
  %r = "quantum.call"(%angle, %selected) <{callee = @outer_selected}> : (f64, !quantum.qubit<2>) -> !quantum.qubit<2>
  %h = "quantum.H"(%r) : (!quantum.qubit<2>) -> !quantum.qubit<2>
  return
}

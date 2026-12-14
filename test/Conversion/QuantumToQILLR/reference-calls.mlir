// RUN: quantum-opt %s --convert-quantum-to-qillr --split-input-file | FileCheck %s --implicit-check-not='!quantum.' --implicit-check-not=unrealized_conversion_cast

// CHECK-LABEL: func.func @concatenated_argument()
// CHECK: %[[A:.*]] = qillr.alloc : !qillr.qreg<1>
// CHECK: %[[B:.*]] = qillr.alloc : !qillr.qreg<1>
// CHECK: %[[BOTH:.*]] = qillr.concat %[[A]], %[[B]] : (!qillr.qreg<1>, !qillr.qreg<1>) -> !qillr.qreg<2>
// CHECK: qillr.call @identity(%[[BOTH]]) : (!qillr.qreg<2>) -> ()
// CHECK-LABEL: func.func @selected_result(
// CHECK-SAME: %[[Q:[^:]+]]: !qillr.qreg<4>) -> !qillr.qreg<2>
// CHECK: %[[TAIL:.*]] = qillr.subview %[[Q]][2] [3] : !qillr.qreg<4> -> !qillr.qreg<2>
// CHECK: return %[[TAIL]] : !qillr.qreg<2>
// CHECK-LABEL: func.func @selected_function_argument()
// CHECK: %[[Q:.*]] = qillr.alloc : !qillr.qreg<2>
// CHECK: %[[TAIL:.*]] = qillr.subview %[[Q]][1] : !qillr.qreg<2> -> !qillr.qreg<1>
// CHECK: call @identity(%[[TAIL]]) : (!qillr.qreg<1>) -> !qillr.qreg<1>
// CHECK-LABEL: func.func @reordered_result(
// CHECK-SAME: %[[Q:[^:]+]]: !qillr.qreg<2>) -> !qillr.qreg<2>
// CHECK: %[[REV:.*]] = qillr.subview %[[Q]][1] [0] [-1] : !qillr.qreg<2> -> !qillr.qreg<2>
// CHECK: return %[[REV]] : !qillr.qreg<2>

"quantum.gate"() <{sym_name = "identity", function_type = (!quantum.qubit<2>) -> !quantum.qubit<2>}> ({
^bb0(%q: !quantum.qubit<2>):
  "quantum.return"(%q) : (!quantum.qubit<2>) -> ()
}) : () -> ()
func.func @concatenated_argument() {
  %a = "quantum.alloc"() : () -> !quantum.qubit<1>
  %b = "quantum.alloc"() : () -> !quantum.qubit<1>
  %m = "quantum.merge"(%a, %b) : (!quantum.qubit<1>, !quantum.qubit<1>) -> !quantum.qubit<2>

  %r = "quantum.call"(%m) <{callee = @identity}> : (!quantum.qubit<2>) -> !quantum.qubit<2>
  return
}

// -----

func.func @selected_result(%q: !quantum.qubit<4>) -> !quantum.qubit<2> {
  %head, %tail = "quantum.split"(%q) : (!quantum.qubit<4>) -> (!quantum.qubit<2>, !quantum.qubit<2>)

  return %tail : !quantum.qubit<2>
}

// -----

func.func @identity(%q: !quantum.qubit<1>) -> !quantum.qubit<1> {
  return %q : !quantum.qubit<1>
}
func.func @selected_function_argument() {
  %q = "quantum.alloc"() : () -> !quantum.qubit<2>
  %head, %tail = "quantum.split"(%q) : (!quantum.qubit<2>) -> (!quantum.qubit<1>, !quantum.qubit<1>)

  %r = func.call @identity(%tail) : (!quantum.qubit<1>) -> !quantum.qubit<1>
  return
}

// -----

func.func @reordered_result(%q: !quantum.qubit<2>) -> !quantum.qubit<2> {
  %head, %tail = "quantum.split"(%q) : (!quantum.qubit<2>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
  %r = "quantum.merge"(%tail, %head) : (!quantum.qubit<1>, !quantum.qubit<1>) -> !quantum.qubit<2>

  return %r : !quantum.qubit<2>
}

// -----

func.func @tail_and_flag(%q: !quantum.qubit<4>, %flag: i32) -> (!quantum.qubit<2>, i32) {
  %head, %tail = quantum.split %q : (!quantum.qubit<4>) -> (!quantum.qubit<2>, !quantum.qubit<2>)
  return %tail, %flag : !quantum.qubit<2>, i32
}

// CHECK-LABEL: func.func @use_selected_result(
// CHECK-SAME: %[[FLAG:[^:]+]]: i32) -> i32
func.func @use_selected_result(%flag: i32) -> i32 {
  // CHECK: %[[ROOT:.*]] = qillr.alloc : !qillr.qreg<4>
  %q = quantum.alloc : !quantum.qubit<4>
  // CHECK: %[[CALL:.*]]:2 = call @tail_and_flag(%[[ROOT]], %[[FLAG]]) : (!qillr.qreg<4>, i32) -> (!qillr.qreg<2>, i32)
  %tail, %result = func.call @tail_and_flag(%q, %flag) : (!quantum.qubit<4>, i32) -> (!quantum.qubit<2>, i32)
  // CHECK: %[[VIEW:.*]] = qillr.subview %[[ROOT]][2] [3] : !qillr.qreg<4> -> !qillr.qreg<2>
  // CHECK: qillr.H %[[VIEW]] : !qillr.qreg<2>
  %next = quantum.H %tail : !quantum.qubit<2>
  // CHECK: return %[[CALL]]#1 : i32
  return %result : i32
}

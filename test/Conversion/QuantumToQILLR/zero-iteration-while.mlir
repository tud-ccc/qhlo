// RUN: quantum-opt %s --convert-quantum-to-qillr | FileCheck %s --implicit-check-not='scf.while' --implicit-check-not='qillr.X' --implicit-check-not='!quantum.' --implicit-check-not='unrealized_conversion_cast'

// The before region executes once even when the body is unreachable. Its
// quantum and classical updates become the loop results, without a backedge.
// CHECK-LABEL: func.func @zero_iterations(
// CHECK-NEXT: %[[Q:.*]] = qillr.alloc : !qillr.qreg<1>
// CHECK-NEXT: %[[INITIAL:.*]] = arith.constant 7 : i64
// CHECK-NEXT: qillr.H %[[Q]][0] : !qillr.qreg<1>
// CHECK-NEXT: %[[ONE:.*]] = arith.constant 1 : i64
// CHECK-NEXT: %[[COUNT:.*]] = arith.addi %[[INITIAL]], %[[ONE]] : i64
// CHECK: %[[ANGLE:.*]] = arith.sitofp %[[COUNT]] : i64 to f64
// CHECK-NEXT: qillr.Rx(%[[ANGLE]]) %[[Q]][0] : !qillr.qreg<1>
// CHECK-NEXT: qillr.deallocate %[[Q]][0] : !qillr.qreg<1>
// CHECK-NEXT: return
func.func @zero_iterations() {
  %q = quantum.alloc : !quantum.qubit<1>
  %initial = arith.constant 7 : i64
  %loop:2 = scf.while (%before = %q, %count = %initial) : (!quantum.qubit<1>, i64) -> (!quantum.qubit<1>, i64) {
    %h = quantum.H %before : !quantum.qubit<1>
    %one = arith.constant 1 : i64
    %next = arith.addi %count, %one : i64
    %false = arith.constant false
    scf.condition(%false) %h, %next : !quantum.qubit<1>, i64
  } do {
  ^bb0(%after: !quantum.qubit<1>, %count: i64):
    %x = quantum.X %after : !quantum.qubit<1>
    %one = arith.constant 1 : i64
    %next = arith.addi %count, %one : i64
    scf.yield %x, %next : !quantum.qubit<1>, i64
  }
  %angle = arith.sitofp %loop#1 : i64 to f64
  %rotated = quantum.Rx(%angle) %loop#0 : !quantum.qubit<1>
  quantum.deallocate %rotated : !quantum.qubit<1>
  return
}

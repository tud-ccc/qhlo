// RUN: quantum-opt %s --split-input-file --convert-qillr-to-quantum --verify-diagnostics
// RUN: not quantum-opt %s --split-input-file --convert-qillr-to-quantum --mlir-print-ir-after-failure --mlir-disable-threading 2>&1 | FileCheck %s --check-prefix=UNCHANGED --implicit-check-not=quantum.alloc --implicit-check-not=quantum.H --implicit-check-not=unrealized_conversion_cast

// Prompt 7 support diagnostics. All source modules must verify. These are
// producer-contract violations for lifting, not QILLR parser/verifier errors.
// Support analysis must reject them before any state construction.

// A root owned outside an SCF region is borrowed within that region.
// UNCHANGED-LABEL: func.func @release_borrowed(
// UNCHANGED-SAME: %{{[^:]+}}: i1)
// UNCHANGED: %[[Q:.*]] = qillr.alloc : !qillr.qreg<1>
// UNCHANGED-NEXT: qillr.H %[[Q]] : !qillr.qreg<1>
// UNCHANGED: qillr.dealloc %[[Q]] : !qillr.qreg<1>
func.func @release_borrowed(%cond: i1) {
  %q = qillr.alloc : !qillr.qreg<1>
  qillr.H %q : !qillr.qreg<1>
  scf.if %cond {
    // expected-error @+1 {{cannot deallocate borrowed state}}
    qillr.dealloc %q : !qillr.qreg<1>
  }
  return
}

// -----

// Each executed iteration must release its local allocation before yielding.
// UNCHANGED-LABEL: func.func @unbalanced_iteration(
// UNCHANGED-SAME: %{{[^:]+}}: index)
// UNCHANGED: %[[LOCAL:.*]] = qillr.alloc : !qillr.qreg<1>
// UNCHANGED-NEXT: qillr.H %[[LOCAL]] : !qillr.qreg<1>
func.func @unbalanced_iteration(%n: index) {
  %zero = arith.constant 0 : index
  %one = arith.constant 1 : index
  scf.for %i = %zero to %n step %one {
    // expected-error @+1 {{requires a balanced region-local allocation lifetime}}
    %local = qillr.alloc : !qillr.qreg<1>
    qillr.H %local : !qillr.qreg<1>
  }
  return
}

// -----

// A view cannot transfer its allocation's ownership through an SCF result.
// UNCHANGED-LABEL: func.func @escape_result(
// UNCHANGED-SAME: %{{[^:]+}}: i1)
// UNCHANGED: %[[LOCAL:.*]] = qillr.alloc : !qillr.qreg<2>
// UNCHANGED-NEXT: %[[VIEW:.*]] = qillr.subview %[[LOCAL]][1] : !qillr.qreg<2> -> !qillr.qreg<1>
// UNCHANGED-NEXT: scf.yield %[[VIEW]] : !qillr.qreg<1>
func.func @escape_result(%cond: i1) {
  %escaped = scf.if %cond -> !qillr.qreg<1> {
    // expected-error @+1 {{cannot let a region-local allocation escape}}
    %local = qillr.alloc : !qillr.qreg<2>
    %view = qillr.subview %local[1] : !qillr.qreg<2> -> !qillr.qreg<1>
    scf.yield %view : !qillr.qreg<1>
  } else {
    %other = qillr.alloc : !qillr.qreg<1>
    scf.yield %other : !qillr.qreg<1>
  }
  qillr.dealloc %escaped : !qillr.qreg<1>
  return
}

// -----

// A while condition is also a region boundary. A local allocation may not be
// transferred from the before region to the after region or the loop result.
// UNCHANGED-LABEL: func.func @escape_condition(
// UNCHANGED-SAME: %{{[^:]+}}: i1)
// UNCHANGED: %[[LOCAL:.*]] = qillr.alloc : !qillr.qreg<1>
// UNCHANGED-NEXT: scf.condition(%{{[^)]+}}) %[[LOCAL]] : !qillr.qreg<1>
func.func @escape_condition(%more: i1) {
  %escaped = scf.while : () -> !qillr.qreg<1> {
    // expected-error @+1 {{cannot let a region-local allocation escape}}
    %local = qillr.alloc : !qillr.qreg<1>
    scf.condition(%more) %local : !qillr.qreg<1>
  } do {
  ^bb0(%local: !qillr.qreg<1>):
    qillr.dealloc %local : !qillr.qreg<1>
    scf.yield
  }
  qillr.dealloc %escaped : !qillr.qreg<1>
  return
}

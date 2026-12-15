// RUN: not quantum-opt %s --split-input-file --convert-qillr-to-quantum --mlir-print-ir-after-failure --mlir-disable-threading 2>&1 | FileCheck %s --implicit-check-not=quantum.

// Support analysis must fail before rewriting any operation in each module.
// CHECK: error: {{requires a live local allocation}}
// CHECK: IR Dump After
// CHECK: func.func @retired_alias()
// CHECK: %[[Q:.*]] = qillr.alloc : !qillr.qreg<3>
// CHECK: qillr.X %[[Q]] : !qillr.qreg<3>
// CHECK: qillr.dealloc %[[Q]] : !qillr.qreg<3>
module {
  func.func @retired_alias() {
    %q = qillr.alloc : !qillr.qreg<3>
    %v = qillr.subview %q[1] : !qillr.qreg<3> -> !qillr.qreg<1>
    qillr.X %q : !qillr.qreg<3>
    qillr.dealloc %q : !qillr.qreg<3>
    qillr.H %v : !qillr.qreg<1>
    return
  }
}

// -----

// CHECK: error: {{requires a live whole owned allocation}}
// CHECK: IR Dump After
// CHECK: func.func @retired_root()
// CHECK: %[[Q:.*]] = qillr.alloc : !qillr.qreg<3>
// CHECK: qillr.X %[[Q]] : !qillr.qreg<3>
// CHECK: qillr.dealloc %[[Q]] : !qillr.qreg<3>
module {
  func.func @retired_root() {
    %q = qillr.alloc : !qillr.qreg<3>
    qillr.X %q : !qillr.qreg<3>
    qillr.dealloc %q : !qillr.qreg<3>
    qillr.dealloc %q : !qillr.qreg<3>
    return
  }
}

// -----

// CHECK: error: {{requires disjoint simultaneous state operands}}
// CHECK: IR Dump After
// CHECK: func.func @overlapping_lanes()
// CHECK: %[[Q:.*]] = qillr.alloc : !qillr.qreg<3>
// CHECK: qillr.X %[[Q]] : !qillr.qreg<3>
// CHECK: qillr.dealloc %[[Q]] : !qillr.qreg<3>
module {
  func.func @overlapping_lanes() {
    %q = qillr.alloc : !qillr.qreg<3>
    %a = qillr.subview %q[0] [1] : !qillr.qreg<3> -> !qillr.qreg<2>
    %b = qillr.subview %q[1] [2] : !qillr.qreg<3> -> !qillr.qreg<2>
    qillr.X %q : !qillr.qreg<3>
    qillr.CNOT %a, %b : !qillr.qreg<2>, !qillr.qreg<2>
    qillr.dealloc %q : !qillr.qreg<3>
    return
  }
}

// -----

// CHECK: error: {{requires matching primitive operand extents}}
// CHECK: IR Dump After
// CHECK: func.func @implicit_broadcast()
// CHECK: %[[Q:.*]] = qillr.alloc : !qillr.qreg<3>
// CHECK: qillr.X %[[Q]] : !qillr.qreg<3>
// CHECK: qillr.dealloc %[[Q]] : !qillr.qreg<3>
module {
  func.func @implicit_broadcast() {
    %q = qillr.alloc : !qillr.qreg<3>
    %a = qillr.subview %q[0] : !qillr.qreg<3> -> !qillr.qreg<1>
    %b = qillr.subview %q[1] [2] : !qillr.qreg<3> -> !qillr.qreg<2>
    qillr.X %q : !qillr.qreg<3>
    qillr.CNOT %a, %b : !qillr.qreg<1>, !qillr.qreg<2>
    qillr.dealloc %q : !qillr.qreg<3>
    return
  }
}

// RUN: quantum-opt %s | quantum-opt | FileCheck %s

// Views borrow storage; only the original allocation is released.
// CHECK-LABEL: func.func @whole_allocation()
func.func @whole_allocation() {
  // CHECK: %[[Q:.*]] = qillr.alloc : !qillr.qreg<6>
  %q = qillr.alloc : !qillr.qreg<6>
  // CHECK: %[[EVEN:.*]] = qillr.subview %[[Q]][0] [4] [2] : !qillr.qreg<6> -> !qillr.qreg<3>
  %even = qillr.subview %q[0] [4] [2] : !qillr.qreg<6> -> !qillr.qreg<3>
  // CHECK: qillr.X %[[EVEN]] : !qillr.qreg<3>
  qillr.X %even : !qillr.qreg<3>
  // CHECK: qillr.dealloc %[[Q]] : !qillr.qreg<6>
  qillr.dealloc %q : !qillr.qreg<6>
  return
}

// RUN: quantum-opt %s | quantum-opt | FileCheck %s

// A large strided view stays compact, including when its last element is 999.
// CHECK-LABEL: @large(
func.func @large(%q: !qillr.qreg<1000>) {
  // CHECK: %[[S:.*]] = qillr.subview %{{.*}}[1] [999] [2] : !qillr.qreg<1000> -> !qillr.qreg<500>
  %s = qillr.subview %q[1] [999] [2] : !qillr.qreg<1000> -> !qillr.qreg<500>
  // CHECK-NEXT: qillr.H %[[S]] : !qillr.qreg<500>
  qillr.H %s : !qillr.qreg<500>
  return
}

// Bounding intervals overlap, but the selected storage locations do not.
// CHECK-LABEL: @interleaved(
func.func @interleaved(%q: !qillr.qreg<8>) {
  %even = qillr.subview %q[0] [6] [2] : !qillr.qreg<8> -> !qillr.qreg<4>
  %odd = qillr.subview %q[1] [7] [2] : !qillr.qreg<8> -> !qillr.qreg<4>
  // CHECK: %[[BOTH:.*]] = qillr.concat %{{.*}}, %{{.*}} : (!qillr.qreg<4>, !qillr.qreg<4>) -> !qillr.qreg<8>
  %both = qillr.concat %even, %odd : (!qillr.qreg<4>, !qillr.qreg<4>) -> !qillr.qreg<8>
  // CHECK-NEXT: qillr.H %[[BOTH]] : !qillr.qreg<8>
  qillr.H %both : !qillr.qreg<8>
  return
}

// CHECK-LABEL: @extreme_stride(
func.func @extreme_stride(%q: !qillr.qreg<1>) {
  // CHECK: %[[S:.*]] = qillr.subview %{{.*}}[0] [0] [-9223372036854775808] : !qillr.qreg<1> -> !qillr.qreg<1>
  %s = qillr.subview %q[0] [0] [-9223372036854775808] : !qillr.qreg<1> -> !qillr.qreg<1>
  // CHECK-NEXT: qillr.H %[[S]] : !qillr.qreg<1>
  qillr.H %s : !qillr.qreg<1>
  return
}

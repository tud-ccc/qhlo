// RUN: quantum-opt %s | FileCheck %s
// RUN: quantum-opt %s --mlir-print-op-generic | FileCheck %s --check-prefix=GENERIC

// Non-divisible ranges retain their inclusive bound without rounding it away.
// CHECK-LABEL: func.func @ranges(
// CHECK: qillr.subview %{{.*}}[1] [6] [2] : !qillr.qreg<8> -> !qillr.qreg<3>
// CHECK: qillr.subview %{{.*}}[6] [1] [-2] : !qillr.qreg<8> -> !qillr.qreg<3>
// CHECK: qillr.subview %{{.*}}[3] : !qillr.qreg<8> -> !qillr.qreg<1>
// CHECK: qillr.subview %{{.*}}[3] [3] [-9223372036854775808] : !qillr.qreg<8> -> !qillr.qreg<1>
// GENERIC: start = 1 : i64, {{.*}}stop = 6 : i64, stride = 2 : i64
func.func @ranges(%q: !qillr.qreg<8>) {
  %a = qillr.subview %q[1] [6] [2] : !qillr.qreg<8> -> !qillr.qreg<3>
  %b = qillr.subview %q[6] [1] [-2] : !qillr.qreg<8> -> !qillr.qreg<3>
  %c = qillr.subview %q[3] : !qillr.qreg<8> -> !qillr.qreg<1>
  %d = qillr.subview %q[3] [3] [-9223372036854775808] : !qillr.qreg<8> -> !qillr.qreg<1>
  return
}

// CHECK-LABEL: func.func @maximum(
// CHECK: qillr.subview %{{.*}}[9223372036854775806] [0] [-1] : !qillr.qreg<9223372036854775807> -> !qillr.qreg<9223372036854775807>
func.func @maximum(%q: !qillr.qreg<9223372036854775807>) {
  %a = qillr.subview %q[9223372036854775806] [0] [-1] : !qillr.qreg<9223372036854775807> -> !qillr.qreg<9223372036854775807>
  return
}

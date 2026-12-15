// RUN: not quantum-opt %s --convert-qillr-to-llvm 2>&1 | FileCheck %s --check-prefix=LLVM
// RUN: not quantum-translate %s --mlir-to-openqasm 2>&1 | FileCheck %s --check-prefix=QASM
// LLVM: QILLR-to-LLVM is unavailable during the explicit-reference migration
// QASM: QILLR-to-QASM is unavailable during the explicit-reference migration

module {
  %q = qillr.alloc : !qillr.qreg<2>
  %one = qillr.subview %q[1] : !qillr.qreg<2> -> !qillr.qreg<1>
  qillr.X %one : !qillr.qreg<1>
}

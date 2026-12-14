// RUN: not quantum-qasm %s --split-input-file 2>&1 | FileCheck %s --implicit-check-not="AST construction" --implicit-check-not="QASM MLIR generation"

// Syntax failures must stop traversal before AST construction and codegen.
// CHECK: error: {{.*}}';'
OPENQASM 2.0; qreg q[;

// -----

// CHECK: error: {{.*}}';'
OPENQASM 3.0; qubit[;

// -----

// The diagnostic column counts UTF-8 bytes, including the two-byte identifier.
OPENQASM 3.0;
qubit π; `
// CHECK: syntax-errors.qasm:{{[0-9]+}}:11: error: token recognition error at: '`'

// RUN: not quantum-qasm -split-input-file %s 2>&1 | FileCheck %s --implicit-check-not=qpu.module

// A destination-free measurement must still be constructed and checked.
OPENQASM 3.0;
bit c;
measure c;
// CHECK: error: measurement requires quantum operands

// -----

OPENQASM 3.0;
bit c;
measure c -> c;
// CHECK: error: measurement requires quantum operands

// -----

// A failed source index must fail AST construction.
OPENQASM 3.0;
qubit[2] q;
bit c;
measure q[1ns] -> c;
// CHECK: error: timing literals are not supported

// -----

// A failed destination index must fail AST construction.
OPENQASM 3.0;
qubit q;
bit[2] c;
measure q -> c[1ns];
// CHECK: error: timing literals are not supported

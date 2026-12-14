// RUN: not quantum-qasm -split-input-file %s 2>&1 | FileCheck %s --implicit-check-not=qpu.module

// Classical values do not become quantum aliases.
OPENQASM 3.0;
bit b;
let a = b;
// CHECK: error: alias requires a quantum reference

// -----

OPENQASM 3.0;
qubit q;
let a = q;
let a = q;
// CHECK: error: redeclaration of 'a'

// -----

OPENQASM 3.0;
let a = a;
// CHECK: error: identifier 'a' is not visible in this scope

// -----

OPENQASM 3.0;
qubit[2] q;
let a = q[1ns];
// CHECK: error: timing literals are not supported

// -----

// Failure in a later concatenation element must propagate.
OPENQASM 3.0;
qubit q;
let a = q ++ $0;
// CHECK: error: hardware qubit operands are not supported

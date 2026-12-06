// RUN: not quantum-qasm -split-input-file %s 2>&1 | FileCheck %s --implicit-check-not=qpu.module

OPENQASM 3.0;
{gate g q {}}
// CHECK: error: gate declarations require global scope

// -----

// Unused definitions are checked too.
OPENQASM 3.0;
gate g q {reset q;}
// CHECK: error: statement is not supported in a gate body

// -----

OPENQASM 3.0;
gate g q {measure q;}
// CHECK: error: statement is not supported in a gate body

// -----

OPENQASM 3.0;
gate g q {let a = q;}
// CHECK: error: statement is not supported in a gate body

// -----

OPENQASM 3.0;
gate g q {for int i in [0:2] {U(0,0,0) q;}}
// CHECK: error: gate-body control flow validation is not implemented yet

// -----

OPENQASM 3.0;
gate g q {g q;}
// CHECK: error: recursive gate definitions are not supported

// -----

// The language primitive is declared before source statements.
OPENQASM 3.0;
gate U q {}
// CHECK: error: redeclaration of 'U'

// -----

// A primitive has a callable signature, but a gate has no expression result.
OPENQASM 3.0;
qubit q;
bit b = U(0,0,0) q;
// CHECK: error: gate applications do not produce expression values

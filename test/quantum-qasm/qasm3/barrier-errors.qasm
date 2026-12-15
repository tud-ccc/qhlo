// RUN: not quantum-qasm -split-input-file %s 2>&1 | FileCheck %s --implicit-check-not=qpu.module

OPENQASM 3.0;
bit c; barrier c;
// CHECK: error: barrier requires a quantum reference

// -----

OPENQASM 3.0;
qubit q; bit c; barrier q,c;
// CHECK: error: barrier requires a quantum reference

// -----

OPENQASM 3.0;
qubit[2] q; barrier q,q[2];
// CHECK: error: index is outside the source extent

// -----

OPENQASM 3.0;
qubit[2] q; int i; barrier q[i];
// CHECK: error: runtime quantum indexing is not supported

// -----

OPENQASM 3.0;
qubit[2] q; barrier q[0:0:1];
// CHECK: error: range step cannot be zero

// -----

OPENQASM 3.0;
bit c; if (false) {barrier c;}
// CHECK: error: barrier requires a quantum reference

// -----

OPENQASM 3.0;
barrier q; qubit q;
// CHECK: error: identifier 'q' is not visible in this scope

// -----

OPENQASM 3.0;
qubit q; gate g a {barrier q;}
// CHECK: error: identifier 'q' is not visible in this scope

// -----

OPENQASM 3.0;
barrier $0;
// CHECK: error: hardware qubit operands are not supported

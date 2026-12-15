// RUN: not quantum-qasm -split-input-file %s 2>&1 | FileCheck %s --implicit-check-not=qpu.module

OPENQASM 3.0;
gate pair a,b {}
int n; let a = n;
// CHECK: error: alias requires a quantum reference

// -----

OPENQASM 3.0;
gate pair a,b {}
array[int,2] a; let b = a ++ a;
// CHECK: error: alias requires a quantum reference

// -----

OPENQASM 3.0;
gate pair a,b {}
let a = 1 + 2;
// CHECK: error: alias requires a quantum reference

// -----

OPENQASM 3.0;
gate pair a,b {}
qubit[4] q; let a = q[{1,1}];
// CHECK: error: quantum reference selection contains duplicate storage locations

// -----

OPENQASM 3.0;
gate pair a,b {}
qubit[4] q; let a = q ++ q[0];
// CHECK: error: quantum reference selection contains duplicate storage locations

// -----

OPENQASM 3.0;
gate pair a,b {}
qubit[4] q; let a = q[0:2] ++ q[2:3];
// CHECK: error: quantum reference selection contains duplicate storage locations

// -----

OPENQASM 3.0;
gate pair a,b {}
qubit[5] q; let a = q[4:-2:0] ++ q[2];
// CHECK: error: quantum reference selection contains duplicate storage locations

// -----

OPENQASM 3.0;
gate pair a,b {}
qubit[4] q; int i; let a = q[i];
// CHECK: error: runtime quantum indexing is not supported

// -----

OPENQASM 3.0;
gate pair a,b {}
qubit[4] q; let a = q[2:1];
// CHECK: error: register selection cannot be empty

// -----

OPENQASM 3.0;
gate pair a,b {}
qubit[4] q; let a = q[1:2]; let b = a[2];
// CHECK: error: index is outside the source extent

// -----

OPENQASM 3.0;
gate pair a,b {}
let a = q; qubit q;
// CHECK: error: identifier 'q' is not visible in this scope

// -----

OPENQASM 3.0;
gate pair a,b {}
qubit q; let a = q; gate g t {reset a;}
// CHECK: error: identifier 'a' is not visible in this scope

// -----

OPENQASM 3.0;
gate pair a,b {}
qubit[2] q; let a = q[-1]; pair q[1],a;
// CHECK: error: gate operands must refer to distinct qubits

// -----

OPENQASM 3.0;
gate pair a,b {}
qubit q; let a = q; let b = a; pair a,b;
// CHECK: error: gate operands must refer to distinct qubits

// -----

OPENQASM 3.0;
gate pair a,b {}
qubit[1] q; qubit[2] r; let a = q; pair a,r;
// CHECK: error: broadcast register operands must have equal lengths

// -----

OPENQASM 3.0;
gate pair a,b {}
qubit q; let a = q; a = q;
// CHECK: error: assignment target is not writable classical storage

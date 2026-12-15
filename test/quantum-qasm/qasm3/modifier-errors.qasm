// RUN: not quantum-qasm -split-input-file %s 2>&1 | FileCheck %s --implicit-check-not=qpu.module

OPENQASM 3.0;
qubit[3] q; qubit[2] rq; int n; complex[float[64]] z; array[float[64],2] r;
ctrl(0) @ U(0,0,0) q[0],q[1];
// CHECK: error: control count must be a positive compile-time integer

// -----

OPENQASM 3.0;
qubit[3] q; qubit[2] rq; int n; complex[float[64]] z; array[float[64],2] r;
negctrl(-1) @ U(0,0,0) q[0],q[1];
// CHECK: error: control count must be a positive compile-time integer

// -----

OPENQASM 3.0;
qubit[3] q; qubit[2] rq; int n; complex[float[64]] z; array[float[64],2] r;
ctrl(1.0) @ U(0,0,0) q[0],q[1];
// CHECK: error: control count must be a positive compile-time integer

// -----

OPENQASM 3.0;
qubit[3] q; qubit[2] rq; int n; complex[float[64]] z; array[float[64],2] r;
ctrl(n) @ U(0,0,0) q[0],q[1];
// CHECK: error: control count must be a positive compile-time integer

// -----

OPENQASM 3.0;
qubit[3] q; qubit[2] rq; int n; complex[float[64]] z; array[float[64],2] r;
ctrl(true) @ U(0,0,0) q[0],q[1];
// CHECK: error: control count must be a positive compile-time integer

// -----

OPENQASM 3.0;
qubit[3] q; qubit[2] rq; int n; complex[float[64]] z; array[float[64],2] r;
ctrl(18446744073709551616) @ gphase(0) q[0];
// CHECK: error: controlled gate arity exceeds the supported range

// -----

OPENQASM 3.0;
qubit[3] q; qubit[2] rq; int n; complex[float[64]] z; array[float[64],2] r;
ctrl(18446744073709551615) @ U(0,0,0) q[0];
// CHECK: error: controlled gate arity exceeds the supported range

// -----

OPENQASM 3.0;
qubit[3] q; qubit[2] rq; int n; complex[float[64]] z; array[float[64],2] r;
ctrl(18446744073709551615) @ ctrl @ gphase(0) q[0];
// CHECK: error: controlled gate arity exceeds the supported range

// -----

OPENQASM 3.0;
qubit[3] q; qubit[2] rq; int n; complex[float[64]] z; array[float[64],2] r;
ctrl(1/0) @ U(0,0,0) q[0],q[1];
// CHECK: error: division by zero

// -----

OPENQASM 3.0;
qubit[3] q; qubit[2] rq; int n; complex[float[64]] z; array[float[64],2] r;
pow(q[0]) @ U(0,0,0) q[0];
// CHECK: error: pow exponent must be a scalar integer or float

// -----

OPENQASM 3.0;
qubit[3] q; qubit[2] rq; int n; complex[float[64]] z; array[float[64],2] r;
pow(z) @ gphase(0);
// CHECK: error: pow exponent must be a scalar integer or float

// -----

OPENQASM 3.0;
qubit[3] q; qubit[2] rq; int n; complex[float[64]] z; array[float[64],2] r;
pow(r) @ gphase(0);
// CHECK: error: pow exponent must be a scalar integer or float

// -----

OPENQASM 3.0;
qubit[3] q; qubit[2] rq; int n; complex[float[64]] z; array[float[64],2] r;
ctrl(2) @ gphase(0) q[0];
// CHECK: error: gate argument count does not match its signature

// -----

OPENQASM 3.0;
qubit[3] q; qubit[2] rq; int n; complex[float[64]] z; array[float[64],2] r;
gphase(0) q[0];
// CHECK: error: gate argument count does not match its signature

// -----

OPENQASM 3.0;
qubit[3] q; qubit[2] rq; int n; complex[float[64]] z; array[float[64],2] r;
ctrl @ gphase(0,1) q[0];
// CHECK: error: gate argument count does not match its signature

// -----

OPENQASM 3.0;
qubit[3] q; qubit[2] rq; int n; complex[float[64]] z; array[float[64],2] r;
negctrl @ ctrl @ gphase(0) q[0],q[0];
// CHECK: error: gate operands must refer to distinct qubits

// -----

OPENQASM 3.0;
qubit[3] q; qubit[2] rq; int n; complex[float[64]] z; array[float[64],2] r;
ctrl @ U(0,0,0) q[0],q;
// CHECK: error: gate operands must refer to distinct qubits

// -----

OPENQASM 3.0;
qubit[3] q; qubit[2] rq; int n; complex[float[64]] z; array[float[64],2] r;
ctrl @ U(0,0,0) q,rq;
// CHECK: error: broadcast register operands must have equal lengths

// -----

OPENQASM 3.0;
qubit[3] q; qubit[2] rq; int n; complex[float[64]] z; array[float[64],2] r;
pow(1/0) @ gphase(0);
// CHECK: error: division by zero

// -----

OPENQASM 3.0;
qubit[3] q; qubit[2] rq; int n; complex[float[64]] z; array[float[64],2] r;
ctrl @ gphase(q[0]) q[1];
// CHECK: error: incompatible implicit conversion

// -----

OPENQASM 3.0;
pow(true) @ gphase(0);
// CHECK: error: pow exponent must be a scalar integer or float

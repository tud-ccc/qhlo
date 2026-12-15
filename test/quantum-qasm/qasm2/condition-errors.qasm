// RUN: not quantum-qasm -split-input-file %s 2>&1 | FileCheck %s --implicit-check-not=qpu.module

OPENQASM 2.0;
qreg q[1]; creg c[1]; if(c==2) reset q;
// CHECK: error: OpenQASM 2 comparison integer does not fit the classical register

// -----

OPENQASM 2.0;
qreg q[1]; creg c[65]; if(c==36893488147419103232) reset q;
// CHECK: error: OpenQASM 2 comparison integer does not fit the classical register

// -----

OPENQASM 2.0;
qreg q[1]; if(q==0) reset q;
// CHECK: error: OpenQASM 2 condition requires a classical register

// -----

OPENQASM 2.0;
qreg q[1]; if(c==0) reset q; creg c[1];
// CHECK: error: identifier 'c' is not visible in this scope

// -----

OPENQASM 2.0;
qreg q[1]; creg c[1]; if(c==1) reset c;
// CHECK: error: reset requires a quantum reference

// -----

OPENQASM 2.0;
qreg q[1]; creg c[1]; if(c==1) U(0,0) q;
// CHECK: error: gate argument count does not match its signature

// -----

OPENQASM 2.0;
qreg q[1]; creg c[1]; if(c==1) CX q[0],q[0];
// CHECK: error: gate operands must refer to distinct qubits

// -----

OPENQASM 2.0;
qreg q[1]; creg c[1]; if(c==1) measure c -> c;
// CHECK: error: measurement requires quantum operands

// -----

OPENQASM 2.0;
qreg q[2]; creg c[1]; if(c==1) measure q -> c;
// CHECK: error: measurement source and destination shapes must match

// -----

OPENQASM 2.0;
include "../Inputs/conditions/registers.inc"; include "../Inputs/conditions/overflow.inc";
// CHECK: error: OpenQASM 2 comparison integer does not fit the classical register

// RUN: not quantum-qasm -split-input-file %s 2>&1 | FileCheck %s --implicit-check-not=qpu.module

OPENQASM 3.0;
while(1ns) {}
// CHECK: error: timing literals are not supported

// -----

OPENQASM 3.0;
while(true) reset $0;
// CHECK: error: hardware qubit operands are not supported

// -----

OPENQASM 3.0;
while(true) int local;
int later = local;
// CHECK: error: identifier 'local' is not visible in this scope

// -----

OPENQASM 3.0;
while(local) {int local = 0;}
// CHECK: error: identifier 'local' is not visible in this scope

// -----

OPENQASM 3.0;
while(true) {break;}
// CHECK: error: OpenQASM 3 construct 'break' is not supported

// -----

OPENQASM 3.0;
while(true) {continue;}
// CHECK: error: OpenQASM 3 construct 'continue' is not supported

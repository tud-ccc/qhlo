// RUN: not quantum-qasm %s 2>&1 | FileCheck %s --implicit-check-not=qpu.module

OPENQASM 2.0;
creg c[1];
if(c==0) reset missing;
// CHECK: error: identifier 'missing' is not visible in this scope

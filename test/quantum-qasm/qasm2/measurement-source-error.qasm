// RUN: not quantum-qasm %s 2>&1 | FileCheck %s --implicit-check-not=qpu.module

OPENQASM 2.0;
creg c[1];
measure c -> c;
// CHECK: error: measurement requires quantum operands

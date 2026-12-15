// RUN: not quantum-qasm %s --split-input-file 2>&1 | FileCheck %s --implicit-check-not="error:"

// These programs pass parsing, name binding, and type checking.
// Replace the code-generation boundary check when MLIR generation is available.

// CHECK: error: QASM MLIR generation is not implemented
OPENQASM 2.0;
qreg q[2]; creg c[1]; creg wide[65];
gate f(theta) a {U(theta,0,0) a;}
if(c==0) U(1,0,0) q[0];
if(c==1) f(1) q;
if(wide==36893488147419103231) reset q;
if(wide==9007199254740993) measure q[0] -> c[0];
if(c==0) measure q[1] -> wide[0];

// -----

// CHECK: error: QASM MLIR generation is not implemented
OPENQASM 2.0;
include "../Inputs/conditions/registers.inc";
include "../Inputs/conditions/operation.inc";

// -----

// CHECK: error: QASM MLIR generation is not implemented
OPENQASM 2.0;
include "qelib1.inc";
qreg q[2]; creg c[2];
h q; cx q[0],q[1]; measure q -> c;
if(c==3) reset q;
barrier q;

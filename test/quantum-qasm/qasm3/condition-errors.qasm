// RUN: not quantum-qasm -split-input-file %s 2>&1 | FileCheck %s --implicit-check-not=qpu.module

OPENQASM 3.0;
if(1) {}
// CHECK: error: condition requires a bool or a scalar bit

// -----

OPENQASM 3.0;
int n; if(n) {}
// CHECK: error: condition requires a bool or a scalar bit

// -----

OPENQASM 3.0;
float f; if(f) {}
// CHECK: error: condition requires a bool or a scalar bit

// -----

OPENQASM 3.0;
qubit q; if(q) {}
// CHECK: error: condition requires a bool or a scalar bit

// -----

OPENQASM 3.0;
bit[1] c; if(c) {}
// CHECK: error: condition requires a bool or a scalar bit

// -----

OPENQASM 3.0;
bit[2] c; if(c) {}
// CHECK: error: condition requires a bool or a scalar bit

// -----

OPENQASM 3.0;
array[bool,1] c; if(c) {}
// CHECK: error: condition requires a bool or a scalar bit

// -----

OPENQASM 3.0;
bit[2] c; if(c==4) {}
// CHECK: error: comparison value does not fit in the bit sequence

// -----

OPENQASM 3.0;
bit[65] c; bool b = c == 36893488147419103232;
// CHECK: error: comparison value does not fit in the bit sequence

// -----

OPENQASM 3.0;
bit[2] c; if(-1!=c) {}
// CHECK: error: comparison value does not fit in the bit sequence

// -----

OPENQASM 3.0;
bit c; if(c==2) {}
// CHECK: error: comparison value does not fit in the bit sequence

// -----

OPENQASM 3.0;
bit[2] c; int n; if(c==n) {}
// CHECK: error: comparison integer width must match the bit sequence length

// -----

OPENQASM 3.0;
bit[2] c; uint[3] n; bool b = n!=c;
// CHECK: error: comparison integer width must match the bit sequence length

// -----

OPENQASM 3.0;
bit[2] c; if(c==true) {}
// CHECK: error: incompatible bit-register operands

// -----

OPENQASM 3.0;
bit[1] c; bit b; if(c==b) {}
// CHECK: error: incompatible bit-register operands

// -----

OPENQASM 3.0;
bit[2] c; bit[3] d; if(c!=d) {}
// CHECK: error: incompatible bit-register operands

// -----

OPENQASM 3.0;
bit[2] c; if(c==1.0) {}
// CHECK: error: incompatible bit-register operands

// -----

OPENQASM 3.0;
bit c; if(c<1) {}
// CHECK: error: incompatible bit-register operands

// -----

OPENQASM 3.0;
if(true) bool local=false; if(local) {}
// CHECK: error: identifier 'local' is not visible in this scope

// -----

OPENQASM 3.0;
if(true) {bool local=false;} else if(local) {}
// CHECK: error: identifier 'local' is not visible in this scope

// -----

OPENQASM 3.0;
if(true) {bool local=false;} if(local) {}
// CHECK: error: identifier 'local' is not visible in this scope

// -----

OPENQASM 3.0;
if(true) {const int local=1; local=0;}
// CHECK: error: assignment target is not writable classical storage

// -----

OPENQASM 3.0;
qubit q; if(false) {} else U(0,0) q;
// CHECK: error: gate argument count does not match its signature

// -----

OPENQASM 3.0;
qubit q; bit b; if(false) measure q -> b[0];
// CHECK: error: expression is not indexable with a known extent

// -----

OPENQASM 3.0;
bit b; if(true) {} else b=measure b;
// CHECK: error: measurement requires quantum operands

// -----

OPENQASM 3.0;
bit b; if(true) {b=1;} else {b=2;}
// CHECK: error: incompatible implicit conversion

// -----

OPENQASM 3.0;
if(true) {} else {int i=1/0;}
// CHECK: error: division by zero

// RUN: not quantum-qasm -split-input-file %s 2>&1 | FileCheck %s --implicit-check-not=qpu.module

OPENQASM 3.0;
for int i in [:3] {}
// CHECK: error: for range requires start and stop bounds

// -----

OPENQASM 3.0;
for int i in [0:] {}
// CHECK: error: for range requires start and stop bounds

// -----

OPENQASM 3.0;
for int i in [0:0:3] {}
// CHECK: error: for range step must not be zero

// -----

OPENQASM 3.0;
for int i in [0:1.5:3] {}
// CHECK: error: range bounds must be integers

// -----

OPENQASM 3.0;
for int i in [true:3] {}
// CHECK: error: range bounds must be integers

// -----

OPENQASM 3.0;
int n; for int i in [0:n] {}
// CHECK: error: runtime for range bounds or steps are not supported yet

// -----

OPENQASM 3.0;
int step; for int i in [0:step:3] {}
// CHECK: error: runtime for range bounds or steps are not supported yet

// -----

OPENQASM 3.0;
for uint[8] i in [-1:3] {}
// CHECK: error: for range value is outside the loop variable's range

// -----

OPENQASM 3.0;
for int[8] i in [0:128] {}
// CHECK: error: for range value is outside the loop variable's range

// -----

OPENQASM 3.0;
for uint[8] i in [0:2:256] {}
// CHECK: error: for range value is outside the loop variable's range

// -----

OPENQASM 3.0;
for int[8] i in {0,128} {}
// CHECK: error: integer initializer is outside the declared type's range

// -----

OPENQASM 3.0;
for int i in {1,2.5} {}
// CHECK: error: incompatible implicit conversion

// -----

OPENQASM 3.0;
int n; for int[8] i in {n} {}
// CHECK: error: incompatible implicit conversion

// -----

OPENQASM 3.0;
array[float,2] a; for int i in a {}
// CHECK: error: incompatible implicit conversion

// -----

OPENQASM 3.0;
array[int,2,2] a; for int i in a {}
// CHECK: error: for iterable requires a statically sized one-dimensional classical bit register or array

// -----

OPENQASM 3.0;
bit b; for bit i in b {}
// CHECK: error: for iterable requires a statically sized one-dimensional classical bit register or array

// -----

OPENQASM 3.0;
qubit[2] q; let alias=q; for int i in alias {}
// CHECK: error: for iterable requires a statically sized one-dimensional classical bit register or array

// -----

OPENQASM 3.0;
for bit[1] b in {0} {}
// CHECK: error: invalid OpenQASM 3 for structure or loop variable

// -----

OPENQASM 3.0;
for int i in [2:0] {bit b; reset b;}
// CHECK: error: reset requires a quantum reference

// -----

OPENQASM 3.0;
for int i in [0:1] {} int n=i;
// CHECK: error: identifier 'i' is not visible in this scope

// -----

OPENQASM 3.0;
for int i in {i} {}
// CHECK: error: identifier 'i' is not visible in this scope

// -----

OPENQASM 3.0;
qubit[2] q; for int i in [0:1] U(0,0,0) q[i];
// CHECK: error: runtime quantum indexing is not supported

// -----

OPENQASM 3.0;
for int i in [0:1] qubit q;
// CHECK: error: qubit and array allocations require global scope

// -----

OPENQASM 3.0;
for int i in [0:1] {array[int,2] a;}
// CHECK: error: qubit and array allocations require global scope

// -----

OPENQASM 3.0;
def bad() {for int i in [0:1] {return;}}
// CHECK: error: early returns are not supported; return must terminate the subroutine body

// -----

OPENQASM 3.0;
for int i in [0:1] {break;}
// CHECK: error: OpenQASM 3 construct 'break' is not supported

// -----

OPENQASM 3.0;
for int i in [0:1] {continue;}
// CHECK: error: OpenQASM 3 construct 'continue' is not supported

// -----

OPENQASM 3.0;
for bit b in [0:2] {}
// CHECK: error: for range value is outside the loop variable's range

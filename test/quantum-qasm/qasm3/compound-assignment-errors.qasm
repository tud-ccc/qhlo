// RUN: not quantum-qasm -split-input-file %s 2>&1 | FileCheck %s --implicit-check-not=qpu.module

OPENQASM 3.0;
int n; n /= 0;
// CHECK: error: division by zero

// -----

OPENQASM 3.0;
int n; n %= 0;
// CHECK: error: division by zero

// -----

OPENQASM 3.0;
int n; n <<= -1;
// CHECK: error: negative shift count

// -----

OPENQASM 3.0;
int n; n += (2147483647 + 1);
// CHECK: error: constant integer operation overflows its type

// -----

OPENQASM 3.0;
int n; n **= (2 ** -1);
// CHECK: error: invalid exponent in integer size expression

// -----

OPENQASM 3.0;
float f; f %= 2;
// CHECK: error: invalid operand types for binary operator

// -----

OPENQASM 3.0;
float f; f &= 2;
// CHECK: error: invalid operand types for binary operator

// -----

OPENQASM 3.0;
float f; f >>= 1;
// CHECK: error: invalid shift operand types

// -----

OPENQASM 3.0;
bit b; b += 1;
// CHECK: error: incompatible bit-register operands

// -----

OPENQASM 3.0;
complex c; c <<= 1;
// CHECK: error: invalid shift operand types

// -----

OPENQASM 3.0;
bit[2] a; bit[3] b; a |= b;
// CHECK: error: incompatible bit-register operands

// -----

OPENQASM 3.0;
bit[1] a; bit b; a ^= b;
// CHECK: error: incompatible bit-register operands

// -----

OPENQASM 3.0;
array[int,2] a; a += a;
// CHECK: error: invalid operand types for binary operator

// -----

OPENQASM 3.0;
int n; n += 1.0im;
// CHECK: error: incompatible implicit conversion

// -----

OPENQASM 3.0;
const int n = 1; n *= 2;
// CHECK: error: assignment target is not writable classical storage

// -----

OPENQASM 3.0;
qubit q; bit b; b &= measure q;
// CHECK: error: measurement compound assignment is not supported

// -----

OPENQASM 3.0;
qubit q; q += 1;
// CHECK: error: assignment target is not writable classical storage

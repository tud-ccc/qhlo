// RUN: not quantum-qasm -split-input-file %s 2>&1 | FileCheck %s --implicit-check-not=qpu.module

OPENQASM 3.0;
return;
// CHECK: error: return requires a subroutine body

// -----

OPENQASM 3.0;
def bad() {return 1;}
// CHECK: error: void subroutine cannot return a value

// -----

OPENQASM 3.0;
def bad() -> int {return;}
// CHECK: error: non-void subroutine must return a value

// -----

OPENQASM 3.0;
def bad() -> int {}
// CHECK: error: non-void subroutine may reach the end without returning a value

// -----

OPENQASM 3.0;
def bad(qubit q) -> int {return q;}
// CHECK: error: incompatible implicit conversion

// -----

OPENQASM 3.0;
def bad(qubit[2] q) -> bit {return measure q;}
// CHECK: error: measurement source and destination shapes must match

// -----

OPENQASM 3.0;
def bad(qubit q) {return; int n = q;}
// CHECK: error: early returns are not supported; return must terminate the subroutine body

// -----

OPENQASM 3.0;
{def nested() {}}
// CHECK: error: subroutine declarations require global scope

// -----

OPENQASM 3.0;
def outer() {def nested() {}}
// CHECK: error: subroutine declarations require global scope

// -----

OPENQASM 3.0;
def bad(int n, float n) {}
// CHECK: error: redeclaration of 'n'

// -----

OPENQASM 3.0;
int captured; def bad() -> int {return captured;}
// CHECK: error: identifier 'captured' is not visible in this scope

// -----

OPENQASM 3.0;
def bad() {qubit q;}
// CHECK: error: qubit and array allocations require global scope

// -----

OPENQASM 3.0;
def bad() {array[int, 2] a;}
// CHECK: error: qubit and array allocations require global scope

// -----

OPENQASM 3.0;
def bad(readonly array[int, 2] a) {a[0] = 1;}
// CHECK: error: assignment target is not writable

// -----

OPENQASM 3.0;
def count(int n) -> int {return n;} int result = count();
// CHECK: error: function argument count does not match its signature

// -----

OPENQASM 3.0;
def count(int n) -> int {return n;} int result = count(1, 2);
// CHECK: error: function argument count does not match its signature

// -----

OPENQASM 3.0;
def use(qubit q) {} use(1);
// CHECK: error: incompatible reference argument

// -----

OPENQASM 3.0;
def use(qubit[2] q) {} qubit q; use(q);
// CHECK: error: incompatible reference argument

// -----

OPENQASM 3.0;
def use(qubit[1] q) {} qubit q; use(q);
// CHECK: error: incompatible reference argument

// -----

OPENQASM 3.0;
def use(qubit a, qubit b) {} qubit q; use(q, q);
// CHECK: error: subroutine quantum arguments must refer to distinct qubits

// -----

OPENQASM 3.0;
def use(qubit[2] a, qubit b) {} qubit[2] q; let alias = q[1]; use(q, alias);
// CHECK: error: subroutine quantum arguments must refer to distinct qubits

// -----

OPENQASM 3.0;
def use(mutable array[int, 2] a) {} def caller(readonly array[int, 2] a) {use(a);}
// CHECK: error: incompatible reference argument

// -----

OPENQASM 3.0;
def use(mutable array[int, 2] a, mutable array[int, 2] b) {} array[int, 2] a; use(a, a);
// CHECK: error: mutable array argument overlap cannot be excluded

// -----

OPENQASM 3.0;
def bad(readonly array[int, #dim=1] a) {}
// CHECK: error: rank-based array reference types are not supported yet

// -----

OPENQASM 3.0;
def bad(bool b) -> int {if (b) {return 1;}}
// CHECK: error: early returns are not supported; return must terminate the subroutine body

// -----

OPENQASM 3.0;
def empty() {} int n = empty();
// CHECK: error: incompatible implicit conversion

// -----

OPENQASM 3.0;
int n = later(); def later() -> int {return 1;}
// CHECK: error: identifier 'later' is not visible in this scope

// -----

OPENQASM 3.0;
def use(qubit q) {} qubit q; bit b = use() q;
// CHECK: error: subroutine calls require OpenQASM 3 parenthesized arguments

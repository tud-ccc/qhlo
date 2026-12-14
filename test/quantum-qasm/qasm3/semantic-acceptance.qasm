// RUN: not quantum-qasm %s --split-input-file 2>&1 | FileCheck %s --implicit-check-not="error:"

// These programs pass parsing, name binding, and type checking.
// Replace the code-generation boundary check when MLIR generation is available.

// CHECK: error: QASM MLIR generation is not implemented
const int size = 2;
gate pair a, b {U(0, 0, 0) a; U(0, 0, 0) b;}
def sample(int n, qubit[size] q, qubit a,
           readonly array[int, 2] data, mutable array[int, 2] out) -> bit {
    n += data[0];
    out[0] = n;
    pair q[0], a;
    reset q[1];
    {return measure a;}
}
qubit[3] q;
array[int, 2] data;
array[int, 2] out;
bit b = sample(1, q[0:1], q[2], data, out);
def empty() {return;}
empty();

// -----

// CHECK: error: QASM MLIR generation is not implemented
def recurse(int n) -> int {return recurse(n);}
def promote(int n) -> float {return n;}
float result = promote(1);

// -----

// CHECK: error: QASM MLIR generation is not implemented
float phase;
int exponent;
const int controls = 1;
qubit[4] q;
gate f(theta) a {pow(theta) @ inv @ U(theta,0,0) a;}
gphase(phase);
inv @ pow(exponent) @ gphase(phase);
negctrl(controls) @ inv @ ctrl @ pow(exponent) @ f(phase) q[0],q[1],q[2];
ctrl(2) @ negctrl @ gphase(phase) q[0],q[1],q[2];
ctrl @ gphase(phase) q;
ctrl @ U(phase,0,0) q[0:1],q[2:3];
pow(-0.5) @ inv @ gphase(phase);

// -----

// CHECK: error: QASM MLIR generation is not implemented
qubit q;
bit b;
bit[1] r;
bool flag;
int count;
b = measure q;
if (b) {int count = 1; if (r[0]) count += 1;}
else {bool count = false;}
if (flag) if (b == 1) reset q; else b = measure q;
if (!b || flag && count > 0) {b = measure q;} else reset q;
if (true) bool local = false; else bool local = true;
if (false) {} else {}

// -----

// CHECK: error: QASM MLIR generation is not implemented
bit[65] bits;
int[65] signedValue;
uint[65] unsignedValue;
bit single;
bool flag;
bit[65] other;
bit[1] one;
const uint[65] maximum = 36893488147419103231;
bool exact = bits == 36893488147419103231;
bool reversed = 9007199254740993 != bits;
bool constant = bits == maximum;
bool signedMatch = bits == signedValue;
bool unsignedMatch = unsignedValue != bits;
bool ordered = bits < other;
bool scalar = single == flag;
bool scalarInteger = single != 0;
bool registerInteger = one == 1;
bool registerString = one == "1";
if (bits == 36893488147419103231 && single == true) {}
if (one != 0) {} else {}
if (bool(bits)) {}

// -----

// CHECK: error: QASM MLIR generation is not implemented
qubit q;
bit flag = 0;
int count = 0;
while (flag) flag = measure q;
while (count < 3) {
    int local = count;
    if (flag) count += 1;
    else {flag = measure q;}
    while (!flag) {flag = measure q;}
    count += local;
}
while (false) bool local = true;
while (true) {bool local = false;}
qubit after;

// -----

// CHECK: error: QASM MLIR generation is not implemented
def rus(qubit data, qubit ancilla) -> bit {
    bit retry = 1;
    int attempts = 0;
    while (retry) {
        reset ancilla;
        ctrl @ U(0,0,0) data, ancilla;
        retry = measure ancilla;
        if (retry) {attempts += 1; U(0,0,0) data;}
        else reset ancilla;
    }
    return retry;
}
def count(int n, mutable array[int,2] out) -> float {
    while (n > 0) {
        int local = n;
        if (n > 1) {while (local > 0) local -= 1;}
        else out[0] = n;
        n -= 1;
    }
    {return n;}
}
def empty(bool enabled, qubit q) {
    if (enabled) while (enabled) {reset q; enabled = false;}
    else {bit b = measure q;}
}
def finish(bool enabled) {while (enabled) enabled = false; return;}
qubit data; qubit ancilla;
bit result = rus(data, ancilla);
array[int,2] out;
float value = count(2, out);
empty(false, data);
finish(true);

// -----

// CHECK: error: QASM MLIR generation is not implemented
def run(qubit ancilla) -> bit {
            bit retry = 1;
            include "../Inputs/subroutine-control/body.inc";
            include "../Inputs/subroutine-control/tail.inc";
        }

// -----

// CHECK: error: QASM MLIR generation is not implemented
const int i = 3;
int total = 0;
array[float,3] values;
bit[3] bits;
for int[8] i in [i:-1:0] {
    i += 1;
    for int j in {i,1,1} total += j;
}
for uint[8] x in [0:3:256] total += x;
for int[8] x in [3:0] total += x;
for int[8] x in [0:-1:3] total += x;
for int[8] x in [-128:127] total += x;
for uint[64] x in [18446744073709551615:18446744073709551615] {}
for int[64] x in [-9223372036854775808:-9223372036854775808] {}
for float f in {1,2.5,values[0]} {f += 1.0;}
for float f in values {f = 0.0;}
for float f in values[1:2] {}
for bool b in bits {b = false;}
for bit b in bits[0:1] {b = 1;}
def sum(readonly array[int,3] data) -> int {
    int result = 0;
    for int value in data {if(value > 0) result += value;}
    return result;
}
qubit q;
for int index in [0:1] U(0,0,0) q;
for uint[8] x in [uint[8](3):-1:uint[8](0)] total += x;
for bit b in {0,1} b = 0;
for bit b in [0:1] b = 0;
for int[i] i in {1,2} i = 0;
for uint[64] x in [0:18446744073709551615] {}
for int[64] x in [-9223372036854775808:9223372036854775807] {}

// -----

// CHECK: error: QASM MLIR generation is not implemented
const int base = 1;
int[8] selector;
qubit q;
bit b;
switch (selector) {
    case base, 2 {int local = 1; b = measure q;}
    default {bool local = false; if (b) reset q;}
    case -1 {while (b) b = measure q;}
}
switch (selector) {case 3 {switch (selector) {case 4 {}}}}
uint[65] wide;
switch (wide) {case 36893488147419103231 {}}
def choose(int tag, qubit q) -> bit {
    bit b;
    switch (tag) {
        case 0 {reset q;}
        case 1,2 {b = measure q;}
        default {for int i in [0:1] U(0,0,0) q;}
    }
    return b;
}
bit result = choose(selector, q);
qubit after;

// -----

// CHECK: error: QASM MLIR generation is not implemented
include "../Inputs/scopes/globals.inc";
bool condition;
if(condition) include "../Inputs/scopes/locals.inc"; else include "../Inputs/scopes/locals.inc";
if(condition) {include "../Inputs/scopes/locals.inc"; local += 1;}
else {include "../Inputs/scopes/locals.inc"; local += 2;}
while(condition) include "../Inputs/scopes/locals.inc";
for int i in [0:0] include "../Inputs/scopes/locals.inc";
{include "../Inputs/scopes/locals.inc"; local += 1;}
switch(0) {case 0 {include "../Inputs/scopes/locals.inc";} default {include "../Inputs/scopes/locals.inc";}}
gate g a {U(0,0,0) a;}
def f(qubit q, readonly array[int,2] src, mutable array[int,2] dst) -> int {
    int outer = 0;
    if(true) {int shadow = 0; outer = src[0];}
    else int shadow = 1;
    for int i in [0:1] {while(false) int shadow = 2;}
    dst[0] = outer;
    return outer;
}
qubit after;
array[int,2] later;
g after;
int value = f(q, data, later);

// -----

// CHECK: error: QASM MLIR generation is not implemented
include "stdgates.inc";
const int count = 2;
qubit[count*2] q;
bit[4] bits;
let alias = q[0:1];
float rotation = 0.5;
int total = 0;
float promoted = total;
gate custom(theta) a,b {ctrl @ U(theta,0,0) a,b;}
negctrl @ inv @ pow(rotation) @ custom(1) q[2],q[0],q[1];
ctrl @ gphase(rotation) alias;
h alias;
bits = measure q;
bits[0] = measure q[0];
total += 1;
if(bits[0]) {rotation = 0.5;} else {rotation = 1.5;}
while(bits[1]) {bits[1] = measure q[1];}
for int i in [0:1] {total += i; U(rotation,0,0) q[0];}
switch(total) {case 0,1 {reset alias;} default {barrier;}}
def sample(qubit a) -> bit {bit b = 1; while(b) {reset a; b=measure a;} return b;}
bit observed = sample(q[3]);
array[int,1,1,1,1,1,1,1] rankSeven;

// -----

// CHECK: error: QASM MLIR generation is not implemented
if(true) {include "../Inputs/audit/constant.inc"; int n=size;}
            if(false) {include "../Inputs/audit/constant.inc"; int n=size;}
            gate x a {U(0,0,0) a;} qubit q; x q;

// -----

// CHECK: error: QASM MLIR generation is not implemented
include "stdgates.inc";
qubit[3] q;
ctrl @ x q[0],q[1];
ccx q[0],q[1],q[2];

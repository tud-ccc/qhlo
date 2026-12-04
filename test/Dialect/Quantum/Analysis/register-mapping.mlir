// REQUIRES: quantum-test-passes
// RUN: quantum-opt --test-register-mapping --split-input-file %s -o /dev/null | FileCheck %s

// Register mapping analysis preserves ordered multi-allocation lanes
// CHECK-LABEL: case ordered_lanes
// CHECK-DAG: a.result0 = [a#0[0], a#0[1], a#0[2], a#0[3]]{{$}}
// CHECK-DAG: b.result0 = [b#0[0], b#0[1]]{{$}}
// CHECK-DAG: reordered.result0 = [a#0[3], a#0[1]]{{$}}
// CHECK-DAG: merged.result0 = [a#0[3], a#0[1], b#0[0]]{{$}}
// CHECK-DAG: split.result0 = [a#0[3]]{{$}}
// CHECK-DAG: split.result1 = [a#0[1], b#0[0]]{{$}}
// CHECK-DAG: h.result0 = [a#0[1], b#0[0]]{{$}}
// CHECK-DAG: cnot.result0 = [a#0[1], b#0[0]]{{$}}
// CHECK-DAG: cnot.result1 = [a#0[2], b#0[1]]{{$}}
module attributes {test.case = "ordered_lanes"} {
  func.func @test() {
    %a = "quantum.alloc"() {test.id = "a"} : () -> !quantum.qubit<4>
    %b = "quantum.alloc"() {test.id = "b"} : () -> !quantum.qubit<2>
    %a0, %a1, %a2, %a3 = "quantum.split"(%a) : (!quantum.qubit<4>) -> (!quantum.qubit<1>, !quantum.qubit<1>, !quantum.qubit<1>, !quantum.qubit<1>)
    %b0, %b1 = "quantum.split"(%b) : (!quantum.qubit<2>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
    %reordered = "quantum.merge"(%a3, %a1) {test.id = "reordered"} : (!quantum.qubit<1>, !quantum.qubit<1>) -> !quantum.qubit<2>
    %merged = "quantum.merge"(%reordered, %b0) {test.id = "merged"} : (!quantum.qubit<2>, !quantum.qubit<1>) -> !quantum.qubit<3>
    %head, %tail = "quantum.split"(%merged) {test.id = "split"} : (!quantum.qubit<3>) -> (!quantum.qubit<1>, !quantum.qubit<2>)
    %h = "quantum.H"(%tail) {test.id = "h"} : (!quantum.qubit<2>) -> !quantum.qubit<2>
    %other = "quantum.merge"(%a2, %b1) : (!quantum.qubit<1>, !quantum.qubit<1>) -> !quantum.qubit<2>
    %control, %target = "quantum.CNOT"(%h, %other) {test.id = "cnot"} : (!quantum.qubit<2>, !quantum.qubit<2>) -> (!quantum.qubit<2>, !quantum.qubit<2>)
    return
  }
}

// -----

// Register mapping analysis preserves equal mappings at branch joins
// CHECK-LABEL: case equal_branch_join
// CHECK-DAG: out.result0 = [a#0[1], a#0[0]]{{$}}
module attributes {test.case = "equal_branch_join"} {
  func.func @test(%condition: i1) {
    %a = "quantum.alloc"() {test.id = "a"} : () -> !quantum.qubit<2>
    %a0, %a1 = "quantum.split"(%a) : (!quantum.qubit<2>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
    %joined = scf.if %condition -> (!quantum.qubit<2>) {
      %m = "quantum.merge"(%a1, %a0) : (!quantum.qubit<1>, !quantum.qubit<1>) -> !quantum.qubit<2>
      %h = "quantum.H"(%m) : (!quantum.qubit<2>) -> !quantum.qubit<2>
      scf.yield %h : !quantum.qubit<2>
    } else {
      %m = "quantum.merge"(%a1, %a0) : (!quantum.qubit<1>, !quantum.qubit<1>) -> !quantum.qubit<2>
      scf.yield %m : !quantum.qubit<2>
    }
    %out = "quantum.H"(%joined) {test.id = "out"} : (!quantum.qubit<2>) -> !quantum.qubit<2>
    return
  }
}

// -----

// Register mapping analysis does not concatenate alternative paths
// CHECK-LABEL: case different_branch_join
// CHECK-DAG: index.result0 = unknown{{$}}
// CHECK-DAG: origin.result0 = unknown{{$}}
// CHECK-DAG: order.result0 = unknown{{$}}
module attributes {test.case = "different_branch_join"} {
  func.func @test(%condition: i1) {
    %a = "quantum.alloc"() {test.id = "a"} : () -> !quantum.qubit<2>
    %a0, %a1 = "quantum.split"(%a) : (!quantum.qubit<2>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
    %b = "quantum.alloc"() : () -> !quantum.qubit<1>
    %differentIndex = scf.if %condition -> (!quantum.qubit<1>) {
      scf.yield %a0 : !quantum.qubit<1>
    } else {
      scf.yield %a1 : !quantum.qubit<1>
    }
    %differentOrigin = scf.if %condition -> (!quantum.qubit<1>) {
      scf.yield %a0 : !quantum.qubit<1>
    } else {
      scf.yield %b : !quantum.qubit<1>
    }
    %differentOrder = scf.if %condition -> (!quantum.qubit<2>) {
      %m = "quantum.merge"(%a0, %a1) : (!quantum.qubit<1>, !quantum.qubit<1>) -> !quantum.qubit<2>
      scf.yield %m : !quantum.qubit<2>
    } else {
      %m = "quantum.merge"(%a1, %a0) : (!quantum.qubit<1>, !quantum.qubit<1>) -> !quantum.qubit<2>
      scf.yield %m : !quantum.qubit<2>
    }
    "quantum.H"(%differentIndex) {test.id = "index"} : (!quantum.qubit<1>) -> !quantum.qubit<1>
    "quantum.H"(%differentOrigin) {test.id = "origin"} : (!quantum.qubit<1>) -> !quantum.qubit<1>
    "quantum.H"(%differentOrder) {test.id = "order"} : (!quantum.qubit<2>) -> !quantum.qubit<2>
    return
  }
}

// -----

// Register mapping analysis treats gate formals as local origins
// CHECK-LABEL: case gate_formals
// CHECK-DAG: h.operand0 = [@helper.arg0[0], @helper.arg0[1]]{{$}}
// CHECK-DAG: h.result0 = [@helper.arg0[0], @helper.arg0[1]]{{$}}
// CHECK-DAG: return.operand0 = [@helper.arg0[0], @helper.arg0[1]]{{$}}
module attributes {test.case = "gate_formals"} {
  "quantum.gate"() <{sym_name = "helper", function_type = (!quantum.qubit<2>) -> !quantum.qubit<2>}> ({
  ^bb0(%q: !quantum.qubit<2>):
    %h = "quantum.H"(%q) {test.id = "h"} : (!quantum.qubit<2>) -> !quantum.qubit<2>
    "quantum.return"(%h) {test.id = "return"} : (!quantum.qubit<2>) -> ()
  }) : () -> ()
}

// -----

// Register mapping analysis instantiates reordered gate results per call
// CHECK-LABEL: case per_call_results
// CHECK-DAG: first.result0 = [b#0[0]]{{$}}
// CHECK-DAG: first.result1 = [a#0[1]]{{$}}
// CHECK-DAG: second.result0 = [a#0[0]]{{$}}
// CHECK-DAG: second.result1 = [b#0[1]]{{$}}
module attributes {test.case = "per_call_results"} {
  "quantum.gate"() <{sym_name = "reverse", function_type = (!quantum.qubit<1>, !quantum.qubit<1>) -> (!quantum.qubit<1>, !quantum.qubit<1>)}> ({
  ^bb0(%a: !quantum.qubit<1>, %b: !quantum.qubit<1>):
    %h = "quantum.H"(%a) : (!quantum.qubit<1>) -> !quantum.qubit<1>
    "quantum.return"(%b, %h) : (!quantum.qubit<1>, !quantum.qubit<1>) -> ()
  }) : () -> ()
  func.func @test() {
    %a = "quantum.alloc"() {test.id = "a"} : () -> !quantum.qubit<2>
    %b = "quantum.alloc"() {test.id = "b"} : () -> !quantum.qubit<2>
    %a0, %a1 = "quantum.split"(%a) : (!quantum.qubit<2>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
    %b0, %b1 = "quantum.split"(%b) : (!quantum.qubit<2>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
    %r0, %r1 = "quantum.call"(%a1, %b0) <{callee = @reverse}> {test.id = "first"} : (!quantum.qubit<1>, !quantum.qubit<1>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
    %s0, %s1 = "quantum.call"(%b1, %a0) <{callee = @reverse}> {test.id = "second"} : (!quantum.qubit<1>, !quantum.qubit<1>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
    return
  }
}

// -----

// Register mapping interface preserves lattice states and ignores angles
// CHECK-LABEL: case primitive_results
// CHECK-DAG: q.result0 = [q#0[0], q#0[1], q#0[2], q#0[3]]{{$}}
// CHECK-DAG: rotate.result0 = [q#0[0], q#0[1], q#0[2], q#0[3]]{{$}}
// CHECK-DAG: merge.result0 = [q#0[0], q#0[1], q#0[2], q#0[3]]{{$}}
// CHECK-DAG: measure.result0 = {{unknown|uninitialized}}{{$}}
// CHECK-DAG: measure.result1 = [q#0[0], q#0[1], q#0[2], q#0[3]]{{$}}
module attributes {test.case = "primitive_results"} {
  func.func @test(%angle: f64) {
    %q = "quantum.alloc"() {test.id = "q"} : () -> !quantum.qubit<4>
    %r = "quantum.Rz"(%q, %angle) {test.id = "rotate"} : (!quantum.qubit<4>, f64) -> !quantum.qubit<4>
    %a, %b = "quantum.split"(%r) {test.id = "split"} : (!quantum.qubit<4>) -> (!quantum.qubit<1>, !quantum.qubit<3>)
    %m = "quantum.merge"(%a, %b) {test.id = "merge"} : (!quantum.qubit<1>, !quantum.qubit<3>) -> !quantum.qubit<4>
    %bits, %out = "quantum.measure"(%m) {test.id = "measure"} : (!quantum.qubit<4>) -> (!quantum.measurement<4>, !quantum.qubit<4>)
    return
  }
}

// -----

// Register mapping analysis treats unsupported producers as unknown
// CHECK-LABEL: case unsupported_producer
// CHECK-DAG: split.operand0 = unknown{{$}}
// CHECK-DAG: split.result0 = unknown{{$}}
// CHECK-DAG: split.result1 = unknown{{$}}
// CHECK-DAG: merge.result0 = unknown{{$}}
module attributes {test.case = "unsupported_producer"} {
  func.func @test() {
    %q = "quantum.alloc"() : () -> !quantum.qubit<2>
    %cast = builtin.unrealized_conversion_cast %q : !quantum.qubit<2> to !quantum.qubit<2>
    %a, %b = "quantum.split"(%cast) {test.id = "split"} : (!quantum.qubit<2>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
    %m = "quantum.merge"(%a, %b) {test.id = "merge"} : (!quantum.qubit<1>, !quantum.qubit<1>) -> !quantum.qubit<2>
    return
  }
}

// -----

// Register mapping transfers preserve identity through reset barrier and swap
// CHECK-LABEL: case physical_identity
// CHECK-DAG: reset.result0 = [a#0[4], a#0[5], b#0[0], b#0[1]]{{$}}
// CHECK-DAG: barrier.result0 = [a#0[4], a#0[5], b#0[0], b#0[1]]{{$}}
// CHECK-DAG: barrier.result1 = [a#0[0], a#0[1]]{{$}}
// CHECK-DAG: barrier.result2 = [a#0[2], a#0[3]]{{$}}
// CHECK-DAG: swap.result0 = [a#0[0], a#0[1]]{{$}}
// CHECK-DAG: swap.result1 = [a#0[2], a#0[3]]{{$}}
// CHECK-DAG: measure.result0 = {{unknown|uninitialized}}{{$}}
// CHECK-DAG: measure.result1 = [a#0[4], a#0[5], b#0[0], b#0[1]]{{$}}
module attributes {test.case = "physical_identity"} {
  func.func @test() {
    %a = "quantum.alloc"() {test.id = "a"} : () -> !quantum.qubit<6>
    %b = "quantum.alloc"() {test.id = "b"} : () -> !quantum.qubit<2>
    %a01, %a23, %a45 = "quantum.split"(%a) : (!quantum.qubit<6>) -> (!quantum.qubit<2>, !quantum.qubit<2>, !quantum.qubit<2>)
    %m = "quantum.merge"(%a45, %b) : (!quantum.qubit<2>, !quantum.qubit<2>) -> !quantum.qubit<4>
    %r = "quantum.reset"(%m) {test.id = "reset"} : (!quantum.qubit<4>) -> !quantum.qubit<4>
    %p, %x, %y = "quantum.barrier"(%r, %a01, %a23) {test.id = "barrier"} : (!quantum.qubit<4>, !quantum.qubit<2>, !quantum.qubit<2>) -> (!quantum.qubit<4>, !quantum.qubit<2>, !quantum.qubit<2>)
    %s0, %s1 = "quantum.SWAP"(%x, %y) {test.id = "swap"} : (!quantum.qubit<2>, !quantum.qubit<2>) -> (!quantum.qubit<2>, !quantum.qubit<2>)
    %bits, %q = "quantum.measure"(%p) {test.id = "measure"} : (!quantum.qubit<4>) -> (!quantum.measurement<4>, !quantum.qubit<4>)
    "quantum.deallocate"(%q) {test.id = "deallocate"} : (!quantum.qubit<4>) -> ()
    "quantum.deallocate"(%s0) : (!quantum.qubit<2>) -> ()
    "quantum.deallocate"(%s1) : (!quantum.qubit<2>) -> ()
    return
  }
}

// -----

// Register mapping solver joins known and unknown branch mappings
// CHECK-LABEL: case known_unknown_join
// CHECK-DAG: a.result0 = [a#0[0], a#0[1]]{{$}}
// CHECK-DAG: known.result0 = [a#0[0], a#0[1]]{{$}}
// CHECK-DAG: out.operand0 = unknown{{$}}
// CHECK-DAG: out.result0 = unknown{{$}}
module attributes {test.case = "known_unknown_join"} {
  func.func @test(%condition: i1) {
    %a = "quantum.alloc"() {test.id = "a"} : () -> !quantum.qubit<2>
    %joined = scf.if %condition -> (!quantum.qubit<2>) {
      %left, %right = "quantum.split"(%a) : (!quantum.qubit<2>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
      %m = "quantum.merge"(%left, %right) : (!quantum.qubit<1>, !quantum.qubit<1>) -> !quantum.qubit<2>
      scf.yield %m : !quantum.qubit<2>
    } else {
      scf.yield %a : !quantum.qubit<2>
    }
    %known = "quantum.H"(%joined) {test.id = "known"} : (!quantum.qubit<2>) -> !quantum.qubit<2>
    %conflict = scf.if %condition -> (!quantum.qubit<2>) {
      %cast = builtin.unrealized_conversion_cast %known : !quantum.qubit<2> to !quantum.qubit<2>
      scf.yield %cast : !quantum.qubit<2>
    } else {
      scf.yield %known : !quantum.qubit<2>
    }
    %out = "quantum.H"(%conflict) {test.id = "out"} : (!quantum.qubit<2>) -> !quantum.qubit<2>
    return
  }
}

// -----

// Register mapping calls compose nested summaries with multi-origin actuals
// CHECK-LABEL: case nested_calls
// CHECK-DAG: outer.body.result0 = [@outer.arg1[1], @outer.arg1[2], @outer.arg1[0]]{{$}}
// CHECK-DAG: first.result0 = [b#0[1], a#0[0], a#0[3]]{{$}}
// CHECK-DAG: second.result0 = [a#0[2], b#0[0], a#0[1]]{{$}}
module attributes {test.case = "nested_calls"} {
  "quantum.gate"() <{sym_name = "outer", function_type = (f64, !quantum.qubit<3>) -> !quantum.qubit<3>}> ({
  ^bb0(%angle: f64, %q: !quantum.qubit<3>):
    %r = "quantum.call"(%q) <{callee = @inner}> : (!quantum.qubit<3>) -> !quantum.qubit<3>
    %out = "quantum.Rz"(%r, %angle) {test.id = "outer.body"} : (!quantum.qubit<3>, f64) -> !quantum.qubit<3>
    "quantum.return"(%out) : (!quantum.qubit<3>) -> ()
  }) : () -> ()
  func.func @test(%angle: f64) {
    %a = "quantum.alloc"() {test.id = "a"} : () -> !quantum.qubit<4>
    %b = "quantum.alloc"() {test.id = "b"} : () -> !quantum.qubit<2>
    %a0, %a1, %a2, %a3 = "quantum.split"(%a) : (!quantum.qubit<4>) -> (!quantum.qubit<1>, !quantum.qubit<1>, !quantum.qubit<1>, !quantum.qubit<1>)
    %b0, %b1 = "quantum.split"(%b) : (!quantum.qubit<2>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
    %m = "quantum.merge"(%a3, %b1, %a0) : (!quantum.qubit<1>, !quantum.qubit<1>, !quantum.qubit<1>) -> !quantum.qubit<3>
    %n = "quantum.merge"(%a1, %a2, %b0) : (!quantum.qubit<1>, !quantum.qubit<1>, !quantum.qubit<1>) -> !quantum.qubit<3>
    %r = "quantum.call"(%angle, %m) <{callee = @outer}> {test.id = "first"} : (f64, !quantum.qubit<3>) -> !quantum.qubit<3>
    %s = "quantum.call"(%angle, %n) <{callee = @outer}> {test.id = "second"} : (f64, !quantum.qubit<3>) -> !quantum.qubit<3>
    return
  }
  "quantum.gate"() <{sym_name = "inner", function_type = (!quantum.qubit<3>) -> !quantum.qubit<3>}> ({
  ^bb0(%q: !quantum.qubit<3>):
    %head, %tail = "quantum.split"(%q) : (!quantum.qubit<3>) -> (!quantum.qubit<1>, !quantum.qubit<2>)
    %out = "quantum.merge"(%tail, %head) : (!quantum.qubit<2>, !quantum.qubit<1>) -> !quantum.qubit<3>
    "quantum.return"(%out) : (!quantum.qubit<3>) -> ()
  }) : () -> ()
}

// -----

// Register mapping calls join live return sites by result
// CHECK-LABEL: case live_returns
// CHECK-DAG: same.result0 = [a#0[0], a#0[1]]{{$}}
// CHECK-DAG: live.result0 = [a#0[0], a#0[1]]{{$}}
// CHECK-DAG: different.result0 = unknown{{$}}
// CHECK-DAG: different.result1 = unknown{{$}}
module attributes {test.case = "live_returns"} {
  func.func @onlyLive(%q: !quantum.qubit<2>) -> !quantum.qubit<2> {
    cf.br ^live
  ^live:
    return %q : !quantum.qubit<2>
  ^dead:
    %local = "quantum.alloc"() : () -> !quantum.qubit<2>
    return %local : !quantum.qubit<2>
  }
  func.func @same(%condition: i1, %q: !quantum.qubit<2>) -> !quantum.qubit<2> {
    cf.cond_br %condition, ^left, ^right
  ^left:
    %h = "quantum.H"(%q) : (!quantum.qubit<2>) -> !quantum.qubit<2>
    return %h : !quantum.qubit<2>
  ^right:
    %z = "quantum.Z"(%q) : (!quantum.qubit<2>) -> !quantum.qubit<2>
    return %z : !quantum.qubit<2>
  }
  func.func @different(%condition: i1, %a: !quantum.qubit<1>, %b: !quantum.qubit<1>) -> (!quantum.qubit<1>, !quantum.qubit<1>) {
    cf.cond_br %condition, ^left, ^right
  ^left:
    return %a, %b : !quantum.qubit<1>, !quantum.qubit<1>
  ^right:
    return %b, %a : !quantum.qubit<1>, !quantum.qubit<1>
  }
  func.func @test(%condition: i1) {
    %a = "quantum.alloc"() {test.id = "a"} : () -> !quantum.qubit<2>
    %same = func.call @same(%condition, %a) {test.id = "same"} : (i1, !quantum.qubit<2>) -> !quantum.qubit<2>
    %live = func.call @onlyLive(%same) {test.id = "live"} : (!quantum.qubit<2>) -> !quantum.qubit<2>
    %a0, %a1 = "quantum.split"(%live) : (!quantum.qubit<2>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
    %x, %y = func.call @different(%condition, %a0, %a1) {test.id = "different"} : (i1, !quantum.qubit<1>, !quantum.qubit<1>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
    return
  }
}

// -----

// Register mapping calls isolate opaque arguments and reject escaping allocations
// CHECK-LABEL: case opaque_calls
// CHECK-DAG: pair.return.operand1 = [@pair.arg1[0]]{{$}}
// CHECK-DAG: opaque.result0 = unknown{{$}}
// CHECK-DAG: pair.result0 = [a#0[0]]{{$}}
// CHECK-DAG: pair.result1 = unknown{{$}}
// CHECK-DAG: fresh.result0 = unknown{{$}}
module attributes {test.case = "opaque_calls"} {
  func.func private @opaque(!quantum.qubit<1>) -> !quantum.qubit<1>
  func.func @fresh() -> !quantum.qubit<1> {
    %q = "quantum.alloc"() : () -> !quantum.qubit<1>
    return %q : !quantum.qubit<1>
  }
  "quantum.gate"() <{sym_name = "pair", function_type = (!quantum.qubit<1>, !quantum.qubit<1>) -> (!quantum.qubit<1>, !quantum.qubit<1>)}> ({
  ^bb0(%a: !quantum.qubit<1>, %b: !quantum.qubit<1>):
    "quantum.return"(%a, %b) {test.id = "pair.return"} : (!quantum.qubit<1>, !quantum.qubit<1>) -> ()
  }) : () -> ()
  func.func @test() {
    %a = "quantum.alloc"() {test.id = "a"} : () -> !quantum.qubit<1>
    %b = "quantum.alloc"() : () -> !quantum.qubit<1>
    %opaque = func.call @opaque(%b) {test.id = "opaque"} : (!quantum.qubit<1>) -> !quantum.qubit<1>
    %x, %y = "quantum.call"(%a, %opaque) <{callee = @pair}> {test.id = "pair"} : (!quantum.qubit<1>, !quantum.qubit<1>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
    %fresh = func.call @fresh() {test.id = "fresh"} : () -> !quantum.qubit<1>
    return
  }
}

// -----

// Register mapping calls conservatively handle direct and mutual recursion
// CHECK-LABEL: case recursive_calls
// CHECK-DAG: self.result0 = unknown{{$}}
// CHECK-DAG: mutual.result0 = unknown{{$}}
module attributes {test.case = "recursive_calls"} {
  "quantum.gate"() <{sym_name = "self", function_type = (!quantum.qubit<1>) -> !quantum.qubit<1>}> ({
  ^bb0(%q: !quantum.qubit<1>):
    %r = "quantum.call"(%q) <{callee = @self}> : (!quantum.qubit<1>) -> !quantum.qubit<1>
    "quantum.return"(%r) : (!quantum.qubit<1>) -> ()
  }) : () -> ()
  "quantum.gate"() <{sym_name = "first", function_type = (!quantum.qubit<1>) -> !quantum.qubit<1>}> ({
  ^bb0(%q: !quantum.qubit<1>):
    %r = "quantum.call"(%q) <{callee = @second}> : (!quantum.qubit<1>) -> !quantum.qubit<1>
    "quantum.return"(%r) : (!quantum.qubit<1>) -> ()
  }) : () -> ()
  "quantum.gate"() <{sym_name = "second", function_type = (!quantum.qubit<1>) -> !quantum.qubit<1>}> ({
  ^bb0(%q: !quantum.qubit<1>):
    %r = "quantum.call"(%q) <{callee = @first}> : (!quantum.qubit<1>) -> !quantum.qubit<1>
    "quantum.return"(%r) : (!quantum.qubit<1>) -> ()
  }) : () -> ()
  func.func @test() {
    %a = "quantum.alloc"() : () -> !quantum.qubit<1>
    %b = "quantum.alloc"() : () -> !quantum.qubit<1>
    %self = "quantum.call"(%a) <{callee = @self}> {test.id = "self"} : (!quantum.qubit<1>) -> !quantum.qubit<1>
    %mutual = "quantum.call"(%b) <{callee = @first}> {test.id = "mutual"} : (!quantum.qubit<1>) -> !quantum.qubit<1>
    return
  }
}

// -----

// Register mapping analysis seeds formals when rooted at a callable
// CHECK-LABEL: case callable_root
// CHECK-DAG: r.operand0 = [@root.arg0[0], @root.arg0[1]]{{$}}
// CHECK-DAG: r.result0 = [@root.arg0[0], @root.arg0[1]]{{$}}
module attributes {test.case = "callable_root", test.analysis_root = "root"} {
  func.func @root(%q: !quantum.qubit<2>, %angle: f64) -> !quantum.qubit<2> {
    %r = "quantum.Rz"(%q, %angle) {test.id = "r"} : (!quantum.qubit<2>, f64) -> !quantum.qubit<2>
    return %r : !quantum.qubit<2>
  }
}

// -----

// Register mapping calls outside the analysis root remain unknown
// CHECK-LABEL: case out_of_scope_call
// CHECK-DAG: call.operand0 = [@root.arg0[0], @root.arg0[1]]{{$}}
// CHECK-DAG: call.result0 = unknown{{$}}
module attributes {test.case = "out_of_scope_call", test.analysis_root = "root"} {
  func.func @identity(%q: !quantum.qubit<2>) -> !quantum.qubit<2> {
    return %q : !quantum.qubit<2>
  }
  func.func @root(%q: !quantum.qubit<2>) -> !quantum.qubit<2> {
    %r = func.call @identity(%q) {test.id = "call"} : (!quantum.qubit<2>) -> !quantum.qubit<2>
    return %r : !quantum.qubit<2>
  }
}

// -----

// for backedge: identity
// CHECK-LABEL: case for_identity
// CHECK-DAG: split.operand0 = [a#0[0], a#0[1], a#0[2], a#0[3]]{{$}}
// CHECK-DAG: merge.result0 = [a#0[0], a#0[1], a#0[2], a#0[3]]{{$}}
// CHECK-DAG: out.operand0 = [a#0[0], a#0[1], a#0[2], a#0[3]]{{$}}
// CHECK-DAG: out.result0 = [a#0[0], a#0[1], a#0[2], a#0[3]]{{$}}
// CHECK-DAG: body.result0 = [a#0[0], a#0[1], a#0[2], a#0[3]]{{$}}
// CHECK-DAG: a.result0 = [a#0[0], a#0[1], a#0[2], a#0[3]]{{$}}
module attributes {test.case = "for_identity"} {
  func.func @test(%lower: index, %upper: index, %step: index) {
    %a = "quantum.alloc"() {test.id = "a"} : () -> !quantum.qubit<4>
    %loop = scf.for %i = %lower to %upper step %step iter_args(%q = %a) -> (!quantum.qubit<4>) {
      %left, %right = "quantum.split"(%q) {test.id = "split"} : (!quantum.qubit<4>) -> (!quantum.qubit<2>, !quantum.qubit<2>)
      %m = "quantum.merge"(%left, %right) {test.id = "merge"} : (!quantum.qubit<2>, !quantum.qubit<2>) -> !quantum.qubit<4>
      %h = "quantum.H"(%m) {test.id = "body"} : (!quantum.qubit<4>) -> !quantum.qubit<4>
      scf.yield %h : !quantum.qubit<4>
    }
    %out = "quantum.H"(%loop) {test.id = "out"} : (!quantum.qubit<4>) -> !quantum.qubit<4>
    return
  }
}

// -----

// for backedge: reordered
// CHECK-LABEL: case for_reordered
// CHECK-DAG: split.operand0 = unknown{{$}}
// CHECK-DAG: merge.result0 = unknown{{$}}
// CHECK-DAG: out.operand0 = unknown{{$}}
// CHECK-DAG: out.result0 = unknown{{$}}
// CHECK-DAG: body.result0 = unknown{{$}}
// CHECK-DAG: a.result0 = [a#0[0], a#0[1], a#0[2], a#0[3]]{{$}}
module attributes {test.case = "for_reordered"} {
  func.func @test(%lower: index, %upper: index, %step: index) {
    %a = "quantum.alloc"() {test.id = "a"} : () -> !quantum.qubit<4>
    %loop = scf.for %i = %lower to %upper step %step iter_args(%q = %a) -> (!quantum.qubit<4>) {
      %left, %right = "quantum.split"(%q) {test.id = "split"} : (!quantum.qubit<4>) -> (!quantum.qubit<2>, !quantum.qubit<2>)
      %m = "quantum.merge"(%right, %left) {test.id = "merge"} : (!quantum.qubit<2>, !quantum.qubit<2>) -> !quantum.qubit<4>
      %h = "quantum.H"(%m) {test.id = "body"} : (!quantum.qubit<4>) -> !quantum.qubit<4>
      scf.yield %h : !quantum.qubit<4>
    }
    %out = "quantum.H"(%loop) {test.id = "out"} : (!quantum.qubit<4>) -> !quantum.qubit<4>
    return
  }
}

// -----

// while backedge: identity
// CHECK-LABEL: case while_identity
// CHECK-DAG: split.operand0 = [a#0[0], a#0[1], a#0[2], a#0[3]]{{$}}
// CHECK-DAG: merge.result0 = [a#0[0], a#0[1], a#0[2], a#0[3]]{{$}}
// CHECK-DAG: out.operand0 = [a#0[0], a#0[1], a#0[2], a#0[3]]{{$}}
// CHECK-DAG: out.result0 = [a#0[0], a#0[1], a#0[2], a#0[3]]{{$}}
// CHECK-DAG: before.operand0 = [a#0[0], a#0[1], a#0[2], a#0[3]]{{$}}
// CHECK-DAG: before.result0 = [a#0[0], a#0[1], a#0[2], a#0[3]]{{$}}
// CHECK-DAG: a.result0 = [a#0[0], a#0[1], a#0[2], a#0[3]]{{$}}
module attributes {test.case = "while_identity"} {
  func.func @test(%condition: i1) {
    %a = "quantum.alloc"() {test.id = "a"} : () -> !quantum.qubit<4>
    %loop = scf.while (%before = %a) : (!quantum.qubit<4>) -> !quantum.qubit<4> {
      %h = "quantum.H"(%before) {test.id = "before"} : (!quantum.qubit<4>) -> !quantum.qubit<4>
      scf.condition(%condition) %h : !quantum.qubit<4>
    } do {
    ^bb0(%after: !quantum.qubit<4>):
      %left, %right = "quantum.split"(%after) {test.id = "split"} : (!quantum.qubit<4>) -> (!quantum.qubit<2>, !quantum.qubit<2>)
      %m = "quantum.merge"(%left, %right) {test.id = "merge"} : (!quantum.qubit<2>, !quantum.qubit<2>) -> !quantum.qubit<4>
      scf.yield %m : !quantum.qubit<4>
    }
    %out = "quantum.H"(%loop) {test.id = "out"} : (!quantum.qubit<4>) -> !quantum.qubit<4>
    return
  }
}

// -----

// while backedge: reordered
// CHECK-LABEL: case while_reordered
// CHECK-DAG: split.operand0 = unknown{{$}}
// CHECK-DAG: merge.result0 = unknown{{$}}
// CHECK-DAG: out.operand0 = unknown{{$}}
// CHECK-DAG: out.result0 = unknown{{$}}
// CHECK-DAG: before.operand0 = unknown{{$}}
// CHECK-DAG: before.result0 = unknown{{$}}
// CHECK-DAG: a.result0 = [a#0[0], a#0[1], a#0[2], a#0[3]]{{$}}
module attributes {test.case = "while_reordered"} {
  func.func @test(%condition: i1) {
    %a = "quantum.alloc"() {test.id = "a"} : () -> !quantum.qubit<4>
    %loop = scf.while (%before = %a) : (!quantum.qubit<4>) -> !quantum.qubit<4> {
      %h = "quantum.H"(%before) {test.id = "before"} : (!quantum.qubit<4>) -> !quantum.qubit<4>
      scf.condition(%condition) %h : !quantum.qubit<4>
    } do {
    ^bb0(%after: !quantum.qubit<4>):
      %left, %right = "quantum.split"(%after) {test.id = "split"} : (!quantum.qubit<4>) -> (!quantum.qubit<2>, !quantum.qubit<2>)
      %m = "quantum.merge"(%right, %left) {test.id = "merge"} : (!quantum.qubit<2>, !quantum.qubit<2>) -> !quantum.qubit<4>
      scf.yield %m : !quantum.qubit<4>
    }
    %out = "quantum.H"(%loop) {test.id = "out"} : (!quantum.qubit<4>) -> !quantum.qubit<4>
    return
  }
}

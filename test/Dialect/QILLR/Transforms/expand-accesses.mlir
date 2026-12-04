// RUN: quantum-opt %s --qillr-expand-accesses | FileCheck %s
// RUN: quantum-opt %s --qillr-expand-accesses --qillr-expand-accesses | FileCheck %s

#odd = #qillr.range<start = 1, stop = 5, stride = 2>
#descending = #qillr.range<start = 6, stop = 0, stride = -3>

func.func @concatenated(%a: !qillr.qreg<8>, %b: !qillr.qreg<4>, %t: !qillr.qreg<6>) {
  // CHECK-LABEL: @concatenated
  // CHECK-SAME: %[[A:.*]]: !qillr.qreg<8>, %[[B:.*]]: !qillr.qreg<4>, %[[T:.*]]: !qillr.qreg<6>
  // CHECK: qillr.CNOT %[[A]][1], %[[T]][0]
  // CHECK-NEXT: qillr.CNOT %[[A]][3], %[[T]][1]
  // CHECK-NEXT: qillr.CNOT %[[A]][5], %[[T]][2]
  // CHECK-NEXT: qillr.CNOT %[[B]][0], %[[T]][3]
  // CHECK-NEXT: qillr.CNOT %[[B]][1], %[[T]][4]
  // CHECK-NEXT: qillr.CNOT %[[B]][2], %[[T]][5]
  "qillr.CNOT"(%a, %b, %t) <{
    operandSegmentSizes = array<i32: 2, 1>,
    controlAccesses = [#odd, #qillr.range<start = 0, stop = 2, stride = 1>]
  }> : (!qillr.qreg<8>, !qillr.qreg<4>, !qillr.qreg<6>) -> ()
  return
}

func.func @scalar_and_descending(%a: !qillr.qreg<2>, %b: !qillr.qreg<8>) {
  // CHECK-LABEL: @scalar_and_descending
  // CHECK: qillr.CNOT %{{.*}}[0], %{{.*}}[6]
  // CHECK-NEXT: qillr.CNOT %{{.*}}[0], %{{.*}}[3]
  // CHECK-NEXT: qillr.CNOT %{{.*}}[0], %{{.*}}[0]
  "qillr.CNOT"(%a, %b) <{
    operandSegmentSizes = array<i32: 1, 1>,
    controlAccesses = [0 : index], targetAccesses = [#descending]
  }> : (!qillr.qreg<2>, !qillr.qreg<8>) -> ()
  return
}

func.func @measurement(%q: !qillr.qreg<8>, %r: !qillr.rreg<3>) {
  // CHECK-LABEL: @measurement
  // CHECK: qillr.measure %{{.*}}[1], %{{.*}}[0]
  // CHECK-NEXT: qillr.measure %{{.*}}[3], %{{.*}}[1]
  // CHECK-NEXT: qillr.measure %{{.*}}[5], %{{.*}}[2]
  "qillr.measure"(%q, %r) <{operandSegmentSizes = array<i32: 1, 1>, inputAccesses = [#odd]}>
    : (!qillr.qreg<8>, !qillr.rreg<3>) -> ()
  return
}

func.func @mixed_full_and_scalar(%a: !qillr.qreg<2>, %b: !qillr.qreg<4>) {
  // CHECK-LABEL: @mixed_full_and_scalar
  // CHECK: qillr.H %{{.*}}[0]
  // CHECK-NEXT: qillr.H %{{.*}}[1]
  // CHECK-NEXT: qillr.H %{{.*}}[3]
  "qillr.H"(%a, %b) <{inputAccesses = [unit, 3 : index]}>
    : (!qillr.qreg<2>, !qillr.qreg<4>) -> ()
  return
}

// Stop is an inclusive bound, not necessarily a selected element.
func.func @nonlanding_stop(%q: !qillr.qreg<6>) {
  // CHECK-LABEL: @nonlanding_stop
  // CHECK: qillr.X %{{.*}}[0]
  // CHECK-NEXT: qillr.X %{{.*}}[2]
  // CHECK-NEXT: qillr.X %{{.*}}[4]
  "qillr.X"(%q) <{inputAccesses = [#qillr.range<start = 0, stop = 5, stride = 2>]}>
    : (!qillr.qreg<6>) -> ()
  return
}

func.func @different_segment_boundaries(%a: !qillr.qreg<2>, %b: !qillr.qreg<4>, %c: !qillr.qreg<3>, %d: !qillr.qreg<3>) {
  // CHECK-LABEL: @different_segment_boundaries
  // CHECK-SAME: %[[A:.*]]: !qillr.qreg<2>, %[[B:.*]]: !qillr.qreg<4>, %[[C:.*]]: !qillr.qreg<3>, %[[D:.*]]: !qillr.qreg<3>
  // CHECK: qillr.CNOT %[[A]][0], %[[C]][0]
  // CHECK-NEXT: qillr.CNOT %[[A]][1], %[[C]][1]
  // CHECK-NEXT: qillr.CNOT %[[B]][0], %[[C]][2]
  // CHECK-NEXT: qillr.CNOT %[[B]][1], %[[D]][0]
  // CHECK-NEXT: qillr.CNOT %[[B]][2], %[[D]][1]
  // CHECK-NEXT: qillr.CNOT %[[B]][3], %[[D]][2]
  "qillr.CNOT"(%a, %b, %c, %d) <{operandSegmentSizes = array<i32: 2, 2>}>
    : (!qillr.qreg<2>, !qillr.qreg<4>, !qillr.qreg<3>, !qillr.qreg<3>) -> ()
  return
}

// CHECK-LABEL: func.func @release_selection(
// CHECK: qillr.deallocate %arg0[3] : !qillr.qreg<4>
// CHECK-NEXT: qillr.deallocate %arg0[2] : !qillr.qreg<4>
// CHECK-NEXT: qillr.deallocate %arg0[1] : !qillr.qreg<4>
// CHECK-NEXT: qillr.deallocate %arg1[0] : !qillr.qreg<2>
// CHECK-NEXT: qillr.deallocate %arg1[1] : !qillr.qreg<2>
func.func @release_selection(%a: !qillr.qreg<4>, %b: !qillr.qreg<2>) {
  qillr.deallocate (%a[3:-1:1], %b) : !qillr.qreg<4>, !qillr.qreg<2>
  return
}

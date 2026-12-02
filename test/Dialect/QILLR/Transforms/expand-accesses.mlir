// RUN: quantum-opt %s --qillr-expand-accesses | FileCheck %s
// RUN: quantum-opt %s --qillr-expand-accesses --qillr-expand-accesses | FileCheck %s

#odd = #qillr.range<start = 1, stop = 5, stride = 2>
#descending = #qillr.range<start = 6, stop = 0, stride = -3>

func.func @concatenated(%a: !qillr.qreg<8>, %b: !qillr.qreg<4>, %t: !qillr.qreg<6>) {
  // CHECK-LABEL: @concatenated
  // CHECK-SAME: %[[A:.*]]: !qillr.qreg<8>, %[[B:.*]]: !qillr.qreg<4>, %[[T:.*]]: !qillr.qreg<6>
  // CHECK: "qillr.CNOT"(%[[A]], %[[T]]) <{controlIndex = [1], operandSegmentSizes = array<i32: 1, 1>, targetIndex = [0]}>
  // CHECK-NEXT: "qillr.CNOT"(%[[A]], %[[T]]) <{controlIndex = [3], operandSegmentSizes = array<i32: 1, 1>, targetIndex = [1]}>
  // CHECK-NEXT: "qillr.CNOT"(%[[A]], %[[T]]) <{controlIndex = [5], operandSegmentSizes = array<i32: 1, 1>, targetIndex = [2]}>
  // CHECK-NEXT: "qillr.CNOT"(%[[B]], %[[T]]) <{controlIndex = [0], operandSegmentSizes = array<i32: 1, 1>, targetIndex = [3]}>
  // CHECK-NEXT: "qillr.CNOT"(%[[B]], %[[T]]) <{controlIndex = [1], operandSegmentSizes = array<i32: 1, 1>, targetIndex = [4]}>
  // CHECK-NEXT: "qillr.CNOT"(%[[B]], %[[T]]) <{controlIndex = [2], operandSegmentSizes = array<i32: 1, 1>, targetIndex = [5]}>
  "qillr.CNOT"(%a, %b, %t) <{
    operandSegmentSizes = array<i32: 2, 1>,
    controlAccesses = [#odd, #qillr.range<start = 0, stop = 2, stride = 1>]
  }> : (!qillr.qreg<8>, !qillr.qreg<4>, !qillr.qreg<6>) -> ()
  return
}

func.func @scalar_and_descending(%a: !qillr.qreg<2>, %b: !qillr.qreg<8>) {
  // CHECK-LABEL: @scalar_and_descending
  // CHECK: controlIndex = [0], operandSegmentSizes = array<i32: 1, 1>, targetIndex = [6]
  // CHECK-NEXT: controlIndex = [0], operandSegmentSizes = array<i32: 1, 1>, targetIndex = [3]
  // CHECK-NEXT: controlIndex = [0], operandSegmentSizes = array<i32: 1, 1>, targetIndex = [0]
  "qillr.CNOT"(%a, %b) <{
    operandSegmentSizes = array<i32: 1, 1>,
    controlAccesses = [0 : index], targetAccesses = [#descending]
  }> : (!qillr.qreg<2>, !qillr.qreg<8>) -> ()
  return
}

func.func @measurement(%q: !qillr.qreg<8>, %r: !qillr.rreg<3>) {
  // CHECK-LABEL: @measurement
  // CHECK: inputIndex = [1], operandSegmentSizes = array<i32: 1, 1>, resultIndex = [0]
  // CHECK-NEXT: inputIndex = [3], operandSegmentSizes = array<i32: 1, 1>, resultIndex = [1]
  // CHECK-NEXT: inputIndex = [5], operandSegmentSizes = array<i32: 1, 1>, resultIndex = [2]
  "qillr.measure"(%q, %r) <{operandSegmentSizes = array<i32: 1, 1>, inputAccesses = [#odd]}>
    : (!qillr.qreg<8>, !qillr.rreg<3>) -> ()
  return
}

func.func @mixed_full_and_scalar(%a: !qillr.qreg<2>, %b: !qillr.qreg<4>) {
  // CHECK-LABEL: @mixed_full_and_scalar
  // CHECK: "qillr.H"(%{{.*}}) <{index = [0]}>
  // CHECK-NEXT: "qillr.H"(%{{.*}}) <{index = [1]}>
  // CHECK-NEXT: "qillr.H"(%{{.*}}) <{index = [3]}>
  "qillr.H"(%a, %b) <{inputAccesses = [unit, 3 : index]}>
    : (!qillr.qreg<2>, !qillr.qreg<4>) -> ()
  return
}

// Stop is an inclusive bound, not necessarily a selected element.
func.func @nonlanding_stop(%q: !qillr.qreg<6>) {
  // CHECK-LABEL: @nonlanding_stop
  // CHECK: index = [0]
  // CHECK-NEXT: index = [2]
  // CHECK-NEXT: index = [4]
  "qillr.X"(%q) <{inputAccesses = [#qillr.range<start = 0, stop = 5, stride = 2>]}>
    : (!qillr.qreg<6>) -> ()
  return
}

func.func @different_segment_boundaries(%a: !qillr.qreg<2>, %b: !qillr.qreg<4>, %c: !qillr.qreg<3>, %d: !qillr.qreg<3>) {
  // CHECK-LABEL: @different_segment_boundaries
  // CHECK-SAME: %[[A:.*]]: !qillr.qreg<2>, %[[B:.*]]: !qillr.qreg<4>, %[[C:.*]]: !qillr.qreg<3>, %[[D:.*]]: !qillr.qreg<3>
  // CHECK: "qillr.CNOT"(%[[A]], %[[C]]) <{controlIndex = [0], operandSegmentSizes = array<i32: 1, 1>, targetIndex = [0]}>
  // CHECK-NEXT: "qillr.CNOT"(%[[A]], %[[C]]) <{controlIndex = [1], operandSegmentSizes = array<i32: 1, 1>, targetIndex = [1]}>
  // CHECK-NEXT: "qillr.CNOT"(%[[B]], %[[C]]) <{controlIndex = [0], operandSegmentSizes = array<i32: 1, 1>, targetIndex = [2]}>
  // CHECK-NEXT: "qillr.CNOT"(%[[B]], %[[D]]) <{controlIndex = [1], operandSegmentSizes = array<i32: 1, 1>, targetIndex = [0]}>
  // CHECK-NEXT: "qillr.CNOT"(%[[B]], %[[D]]) <{controlIndex = [2], operandSegmentSizes = array<i32: 1, 1>, targetIndex = [1]}>
  // CHECK-NEXT: "qillr.CNOT"(%[[B]], %[[D]]) <{controlIndex = [3], operandSegmentSizes = array<i32: 1, 1>, targetIndex = [2]}>
  "qillr.CNOT"(%a, %b, %c, %d) <{operandSegmentSizes = array<i32: 2, 2>}>
    : (!qillr.qreg<2>, !qillr.qreg<4>, !qillr.qreg<3>, !qillr.qreg<3>) -> ()
  return
}

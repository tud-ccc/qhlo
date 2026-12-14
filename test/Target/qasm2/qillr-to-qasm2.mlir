// RUN: quantum-translate --mlir-to-openqasm %s | FileCheck %s

module {
  qpu.module @qpu {
    "qpu.circuit"() <{function_type = () -> tensor<2xi1>, sym_name = "main"}> ({
// CHECK: OPENQASM 2.0;
// CHECK-NEXT: include "qelib1.inc";
// CHECK: qreg [[q0:q.+]][3];
%q0 = "qillr.alloc"() : () -> (!qillr.qreg<3>)
// CHECK: creg [[c0:c.+]][2];
%initial = tensor.empty() : tensor<2xi1>
// Basic gates and operations
// CHECK-NEXT: h [[q0]][0];
"qillr.H"(%q0) <{index = [0]}> : (!qillr.qreg<3>) -> ()
// CHECK-NEXT: x [[q0]][1];
"qillr.X"(%q0) <{index = [1]}> : (!qillr.qreg<3>) -> ()
// CHECK-NOT: arith.constant
%c1 = arith.constant 0.1 : f64
%c2 = arith.constant 0.2 : f64
%c3 = arith.constant 0.3 : f64
// CHECK-NEXT: u3({{.+}},{{.+}},{{.+}}) [[q0]][2];
"qillr.U3"(%q0, %c1, %c2, %c3) <{index = [2]}> : (!qillr.qreg<3>, f64, f64, f64) -> ()
// CHECK-NEXT: cx [[q0]][0], [[q0]][1];
"qillr.CNOT"(%q0, %q0) <{controlIndex = [0], operandSegmentSizes = array<i32: 1, 1>, targetIndex = [1]}> : (!qillr.qreg<3>, !qillr.qreg<3>) -> ()
// CHECK-NEXT: z [[q0]][0];
"qillr.Z"(%q0) <{index = [0]}>: (!qillr.qreg<3>) -> ()
// CHECK-NEXT: y [[q0]][1];
"qillr.Y"(%q0) <{index = [1]}>: (!qillr.qreg<3>) -> ()
// CHECK-NEXT: rx({{.*}}) [[q0]][2];
"qillr.Rx"(%q0, %c1) <{index = [2]}> : (!qillr.qreg<3>, f64) -> ()
// CHECK-NEXT: ry({{.*}}) [[q0]][0];
"qillr.Ry"(%q0, %c2) <{index = [0]}> : (!qillr.qreg<3>, f64) -> ()
// CHECK-NEXT: rz({{.*}}) [[q0]][1];
"qillr.Rz"(%q0, %c3) <{index = [1]}> : (!qillr.qreg<3>, f64) -> ()
// CHECK-NEXT: u2({{.*}},{{.*}}) [[q0]][2];
"qillr.U2"(%q0, %c1, %c2) <{index = [2]}> : (!qillr.qreg<3>, f64, f64) -> ()
// CHECK-NEXT: u1({{.*}}) [[q0]][0];
"qillr.U1"(%q0, %c3) <{index = [0]}> : (!qillr.qreg<3>, f64) -> ()
// CHECK-NEXT: s [[q0]][1];
"qillr.S"(%q0) <{index = [1]}> : (!qillr.qreg<3>) -> ()
// CHECK-NEXT: sdg [[q0]][2];
"qillr.Sdg"(%q0) <{index = [2]}>: (!qillr.qreg<3>) -> ()
// CHECK-NEXT: t [[q0]][0];
"qillr.T"(%q0) <{index = [0]}>: (!qillr.qreg<3>) -> ()
// CHECK-NEXT: tdg [[q0]][1];
"qillr.Tdg"(%q0) <{index = [1]}>: (!qillr.qreg<3>) -> ()
// Extended multi-qubit gates
// CHECK-NEXT: cz [[q0]][0], [[q0]][2];
"qillr.Cz"(%q0, %q0) <{controlIndex = [0], operandSegmentSizes = array<i32: 1, 1>, targetIndex = [2]}>: (!qillr.qreg<3>, !qillr.qreg<3>) -> ()
// CHECK-NEXT: crz({{.*}}) [[q0]][1], [[q0]][0];
"qillr.CRz"(%q0, %q0, %c3) <{controlIndex = [1], operandSegmentSizes = array<i32: 1, 1, 1>, targetIndex = [0]}> : (!qillr.qreg<3>, !qillr.qreg<3>, f64) -> ()
// CHECK-NEXT: cry({{.*}}) [[q0]][2], [[q0]][1];
"qillr.CRy"(%q0, %q0, %c2) <{controlIndex = [2], operandSegmentSizes = array<i32: 1, 1, 1>, targetIndex = [1]}> : (!qillr.qreg<3>, !qillr.qreg<3>, f64) -> ()
// CHECK-NEXT: ccx [[q0]][0], [[q0]][1], [[q0]][2];
"qillr.CCX"(%q0, %q0, %q0) <{control1Index = [0], control2Index = [1], operandSegmentSizes = array<i32: 1, 1, 1>, targetIndex = [2]}> : (!qillr.qreg<3>, !qillr.qreg<3>, !qillr.qreg<3>) -> ()
// CHECK-NEXT: barrier [[q0]][0], [[q0]][1], [[q0]][2];
"qillr.barrier"(%q0, %q0, %q0) <{indices = [0, 1, 2]}> : (!qillr.qreg<3>, !qillr.qreg<3>, !qillr.qreg<3>) -> ()
// CHECK-NEXT: swap [[q0]][1], [[q0]][2];
"qillr.swap"(%q0, %q0) <{lhsIndex = [1], operandSegmentSizes = array<i32: 1, 1>, rhsIndex = [2]}> : (!qillr.qreg<3>, !qillr.qreg<3>) -> ()
// Measurement utilities
// CHECK-NEXT: measure [[q0]][2] -> [[c0]][1];
%selected = qillr.subview %q0[2] : !qillr.qreg<3> -> !qillr.qreg<1>
%outcome = qillr.measure %selected : (!qillr.qreg<1>) -> !qpu.measurement<1>
// CHECK-NOT: qpu.to_bits
%bits = qpu.to_bits %outcome : !qpu.measurement<1> to tensor<1xi1>
%mread = tensor.insert_slice %bits into %initial[1] [1] [1] : tensor<1xi1> into tensor<2xi1>
// CHECK-NEXT: reset [[q0]][2];
"qillr.reset"(%q0) <{index = [2]}> : (!qillr.qreg<3>) -> ()
  "qpu.return"(%mread) : (tensor<2xi1>) -> ()
    }) : () -> ()
  }
  func.func public @qasm_main() -> tensor<2xi1> {
    %0 = tensor.empty() : tensor<2xi1>
    %1 = qpu.execute @qpu::@main ins() outs(%0 : tensor<2xi1>)
    return %1 : tensor<2xi1>
  }
}

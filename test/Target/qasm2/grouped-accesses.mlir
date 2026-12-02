// RUN: quantum-translate --mlir-to-openqasm %s | FileCheck %s

module {
  qpu.module @device {
    "qpu.circuit"() <{function_type = () -> (), sym_name = "main"}> ({
      // CHECK: qreg [[A:q[0-9]+]][8];
      %a = "qillr.alloc"() : () -> !qillr.qreg<8>
      // CHECK: qreg [[B:q[0-9]+]][4];
      %b = "qillr.alloc"() : () -> !qillr.qreg<4>
      // CHECK: qreg [[T:q[0-9]+]][6];
      %t = "qillr.alloc"() : () -> !qillr.qreg<6>
      // CHECK-NEXT: cx [[A]][1], [[T]][0];
      // CHECK-NEXT: cx [[A]][3], [[T]][1];
      // CHECK-NEXT: cx [[A]][5], [[T]][2];
      // CHECK-NEXT: cx [[B]][0], [[T]][3];
      // CHECK-NEXT: cx [[B]][1], [[T]][4];
      // CHECK-NEXT: cx [[B]][2], [[T]][5];
      "qillr.CNOT"(%a, %b, %t) <{
        operandSegmentSizes = array<i32: 2, 1>,
        controlAccesses = [#qillr.range<start = 1, stop = 5, stride = 2>,
                           #qillr.range<start = 0, stop = 2, stride = 1>]
      }> : (!qillr.qreg<8>, !qillr.qreg<4>, !qillr.qreg<6>) -> ()
      "qpu.return"() : () -> ()
    }) : () -> ()
  }
}

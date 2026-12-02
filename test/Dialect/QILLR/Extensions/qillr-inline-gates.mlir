// RUN: quantum-opt %s --split-input-file -inline | FileCheck %s

qpu.module @test {

// CHECK-NOT: "qillr.gate"
"qillr.gate"() <{function_type = (!qillr.qreg<1>) -> (), sym_name = "test"}> ({
  ^bb0(%q0: !qillr.qreg<1>):
    "qillr.X" (%q0) : (!qillr.qreg<1>) -> ()
    "qillr.return"() : () -> ()
}) : () -> ()

// CHECK-LABEL: func.func @test_gate_inlining(
// CHECK: ) {
func.func @test_gate_inlining() {
  // CHECK-NEXT: %[[Q:.+]] = "qillr.alloc"() : () -> !qillr.qreg<1>
  %q = "qillr.alloc"() : () -> (!qillr.qreg<1>)
  // CHECK-NEXT: "qillr.X"(%[[Q]]) <{index = []}> : (!qillr.qreg<1>) -> ()
  "qillr.call"(%q) <{callee = @test}> : (!qillr.qreg<1>) -> ()
  // CHECK-NEXT: "qillr.reset"(%[[Q]]) <{index = []}> : (!qillr.qreg<1>) -> ()
  "qillr.reset"(%q) : (!qillr.qreg<1>) -> ()
  return
}

}



//-------

qpu.module @qpu {

// CHECK-NOT: "qillr.gate"
"qillr.gate"() <{function_type = (!qillr.qreg<1>) -> (), sym_name = "test_gate"}> ({
  ^bb0(%q0: !qillr.qreg<1>):
    "qillr.X" (%q0) : (!qillr.qreg<1>) -> ()
    "qillr.return"() : () -> ()
}) : () -> ()

// CHECK: "qpu.circuit"() {{.*}} sym_name = "test_circuit"}
"qpu.circuit"() <{function_type = () -> (), sym_name = "test_circuit"}>({
  // CHECK-NEXT: %[[Q:.+]] = "qillr.alloc"() : () -> !qillr.qreg<1>
  %q = "qillr.alloc"() : () -> (!qillr.qreg<1>)
  // CHECK-NEXT: "qillr.X"(%[[Q]]) <{index = []}> : (!qillr.qreg<1>) -> ()
  "qillr.call"(%q) <{callee = @test_gate}> : (!qillr.qreg<1>) -> ()
  // CHECK-NEXT: "qillr.reset"(%[[Q]]) <{index = []}> : (!qillr.qreg<1>) -> ()
  "qillr.reset"(%q) : (!qillr.qreg<1>) -> ()
  "qpu.return"() : () -> ()
}) : () -> ()
}

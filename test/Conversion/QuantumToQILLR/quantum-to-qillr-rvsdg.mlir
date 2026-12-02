// RUN: quantum-opt %s --convert-quantum-to-qillr -split-input-file | FileCheck %s

// CHECK-LABEL: func.func @rvdsg_gamma(
func.func @rvdsg_gamma(%b : i1) {
    // CHECK: %[[PRED:.*]] = rvsdg.match
    %predicate = rvsdg.match(%b : i1) [
            #rvsdg.matchRule<0 -> 1>,
            #rvsdg.matchRule<1 -> 0>
    ] -> !rvsdg.ctrl<2>
    // CHECK: %[[Q:.*]] = "qillr.alloc"()  : () -> !qillr.qreg<1>
    %q = "quantum.alloc"() : () -> !quantum.qubit<1>
    // CHECK: rvsdg.gamma(%[[PRED]] : <2>) (%[[Q]]: !qillr.qreg<1>)
    %q2 = rvsdg.gamma (%predicate : !rvsdg.ctrl<2>) (%q : !quantum.qubit<1>):[
        // CHECK: (%[[Q1:.*]]: !qillr.qreg<1>): {
        (%q: !quantum.qubit<1>):{
            // CHECK: "qillr.X"(%[[Q1]]) <{index = [0]}> : (!qillr.qreg<1>) -> ()
            %qX = "quantum.X"(%q): (!quantum.qubit<1>) -> !quantum.qubit<1>
            // CHECK: rvsdg.yield (%[[Q1]]: !qillr.qreg<1>)
            rvsdg.yield (%qX:!quantum.qubit<1>)
        },
        // CHECK: (%[[Q2:.*]]: !qillr.qreg<1>): {
        (%q: !quantum.qubit<1>):{
            // CHECK: "qillr.Z"(%[[Q2]]) <{index = [0]}> : (!qillr.qreg<1>) -> ()
            %qZ = "quantum.Z"(%q): (!quantum.qubit<1>) -> !quantum.qubit<1>
            // CHECK: rvsdg.yield (%[[Q2]]: !qillr.qreg<1>)
            rvsdg.yield (%qZ:!quantum.qubit<1>)
        }
    // CHECK: ] -> !qillr.qreg<1>
    ] -> !quantum.qubit<1>

    return
}

 //-------

 // CHECK-LABEL: func.func @rvdsg_gamma_qillr(
func.func @rvdsg_gamma_qillr(%b : i1) {
    // CHECK: %[[PRED:.*]] = rvsdg.match
    %predicate = rvsdg.match(%b : i1) [
            #rvsdg.matchRule<0 -> 1>,
            #rvsdg.matchRule<1 -> 0>
    ] -> !rvsdg.ctrl<2>
    // CHECK: %[[Q:.*]] = "qillr.alloc"() : () -> !qillr.qreg<1>
    %q = "quantum.alloc"() : () -> !quantum.qubit<1>
    // CHECK: %[[QOUT:.*]] = rvsdg.gamma(%[[PRED]] : <2>) (%[[Q]]: !qillr.qreg<1>)
    %q2 = rvsdg.gamma (%predicate : !rvsdg.ctrl<2>) (%q : !quantum.qubit<1>):[
        // CHECK: (%[[Q1:.*]]: !qillr.qreg<1>): {
        (%q: !quantum.qubit<1>):{
            // CHECK: "qillr.X"(%[[Q1]]) <{index = [0]}> : (!qillr.qreg<1>) -> ()
            %qX = "quantum.X"(%q): (!quantum.qubit<1>) -> !quantum.qubit<1>
            // CHECK: rvsdg.yield (%[[Q1]]: !qillr.qreg<1>)
            rvsdg.yield (%qX:!quantum.qubit<1>)
        },
        // CHECK: (%[[Q2:.*]]: !qillr.qreg<1>): {
        (%q: !quantum.qubit<1>):{
            // CHECK: rvsdg.yield (%[[Q2]]: !qillr.qreg<1>)
            rvsdg.yield (%q:!quantum.qubit<1>)
        }
    // CHECK: ] -> !qillr.qreg<1>
    ] -> !quantum.qubit<1>
    // CHECK: "qillr.H"(%[[QOUT]]) <{index = [0]}> : (!qillr.qreg<1>) -> ()
    %q3 = "quantum.H" (%q2) : (!quantum.qubit<1>) -> !quantum.qubit<1>
    // CHECK: "qillr.deallocate"(%[[QOUT]]) <{index = [0]}> : (!qillr.qreg<1>) -> ()
    "quantum.deallocate" (%q3) : (!quantum.qubit<1>) -> ()
    return
}

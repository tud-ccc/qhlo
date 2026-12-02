// RUN: quantum-opt %s --convert-quantum-to-qillr -split-input-file | FileCheck %s
// RUN: quantum-opt %s --convert-quantum-to-qillr --canonicalize -split-input-file | FileCheck %s --check-prefix=CANON

// CHECK-LABEL: func.func @scf_if(
// CANON-LABEL: func.func @scf_if(
func.func @scf_if(%b : i1) {
    // CHECK: %[[Q:.*]] = "qillr.alloc"() : () -> !qillr.qreg<1>
    %q = "quantum.alloc"() : () -> !quantum.qubit<1>

    // CHECK: %[[QOUT:.*]] = scf.if {{.*}} -> (!qillr.qreg<1>) {
    // CANON: scf.if {{.*}} {
    %q2 = scf.if %b -> (!quantum.qubit<1>) {
        // CHECK: "qillr.X"(%[[Q]]) <{index = [0]}> : (!qillr.qreg<1>) -> ()
        %qX = "quantum.X"(%q) : (!quantum.qubit<1>) -> !quantum.qubit<1>

        // CHECK: scf.yield %[[Q]] : !qillr.qreg<1>
        // CANON-NOT: scf.yield
        scf.yield %qX : !quantum.qubit<1>
    } else {
        // CHECK: "qillr.Z"(%[[Q]]) <{index = [0]}> : (!qillr.qreg<1>) -> ()
        %qZ = "quantum.Z"(%q) : (!quantum.qubit<1>) -> !quantum.qubit<1>

        // CHECK: scf.yield %[[Q]] : !qillr.qreg<1>
        // CANON-NOT: scf.yield
        scf.yield %qZ : !quantum.qubit<1>
    }

    // CANON: return
    return
}

// -----

// CHECK-LABEL: func.func @scf_if_qillr(
// CANON-LABEL: func.func @scf_if_qillr(
func.func @scf_if_qillr(%b : i1) {
    // CHECK: %[[Q:.*]] = "qillr.alloc"() : () -> !qillr.qreg<1>
    // CANON: %[[Q:.*]] = "qillr.alloc"() : () -> !qillr.qreg<1>
    %q = "quantum.alloc"() : () -> !quantum.qubit<1>

    // CHECK: %[[QOUT:.*]] = scf.if {{.*}} -> (!qillr.qreg<1>) {
    // CANON: scf.if {{.*}} {
    %q2 = scf.if %b -> (!quantum.qubit<1>) {
        // CHECK: "qillr.X"(%[[Q]]) <{index = [0]}> : (!qillr.qreg<1>) -> ()
        %qX = "quantum.X"(%q) : (!quantum.qubit<1>) -> !quantum.qubit<1>

        // CHECK: scf.yield %[[Q]] : !qillr.qreg<1>
        // CANON-NOT: scf.yield
        scf.yield %qX : !quantum.qubit<1>
    } else {
        // CHECK: scf.yield %[[Q]] : !qillr.qreg<1>
        // CANON-NOT: scf.yield
        scf.yield %q : !quantum.qubit<1>
    }

    // CHECK: "qillr.H"(%[[QOUT]]) <{index = [0]}> : (!qillr.qreg<1>) -> ()
    // CANON: "qillr.H"(%[[Q]]) <{index = [0]}> : (!qillr.qreg<1>) -> ()
    %q3 = "quantum.H"(%q2) : (!quantum.qubit<1>) -> !quantum.qubit<1>

    // CHECK: "qillr.deallocate"(%[[QOUT]]) <{index = [0]}> : (!qillr.qreg<1>) -> ()
    // CANON: "qillr.deallocate"(%[[Q]]) <{index = [0]}> : (!qillr.qreg<1>) -> ()
    "quantum.deallocate"(%q3) : (!quantum.qubit<1>) -> ()

    // CANON: return
    return
}

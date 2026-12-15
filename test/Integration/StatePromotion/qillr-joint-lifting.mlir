// RUN: %PYTHON %S/Inputs/qillr_joint_lifting.py %s

module {
  func.func @joint() {
    %theta = arith.constant 0.37 : f64
    %q = qillr.alloc : !qillr.qreg<6>
    %r = qillr.alloc : !qillr.qreg<2>
    %q0 = qillr.subview %q[0] : !qillr.qreg<6> -> !qillr.qreg<1>
    %q1 = qillr.subview %q[1] : !qillr.qreg<6> -> !qillr.qreg<1>
    %q2 = qillr.subview %q[2] : !qillr.qreg<6> -> !qillr.qreg<1>
    %q4 = qillr.subview %q[4] : !qillr.qreg<6> -> !qillr.qreg<1>
    %r0 = qillr.subview %r[0] : !qillr.qreg<2> -> !qillr.qreg<1>
    %r1 = qillr.subview %r[1] : !qillr.qreg<2> -> !qillr.qreg<1>
    %even = qillr.subview %q[0] [4] [2] : !qillr.qreg<6> -> !qillr.qreg<3>
    %odd = qillr.subview %q[5] [1] [-2] : !qillr.qreg<6> -> !qillr.qreg<3>
    %lhs = qillr.concat %q4, %r1 : (!qillr.qreg<1>, !qillr.qreg<1>) -> !qillr.qreg<2>
    %rhs = qillr.concat %r0, %q2 : (!qillr.qreg<1>, !qillr.qreg<1>) -> !qillr.qreg<2>
    %a = qillr.subview %q[1] [3] : !qillr.qreg<6> -> !qillr.qreg<3>
    %b = qillr.subview %q[2] [4] : !qillr.qreg<6> -> !qillr.qreg<3>
    qillr.H %q : !qillr.qreg<6>
    qillr.H %r : !qillr.qreg<2>
    qillr.Rz(%theta) %q0 : !qillr.qreg<1>
    qillr.Rz(%theta) %q4 : !qillr.qreg<1>
    qillr.H %q4 : !qillr.qreg<1>
    qillr.CNOT %even, %odd : !qillr.qreg<3>, !qillr.qreg<3>
    qillr.Cz %q0, %q1 : !qillr.qreg<1>, !qillr.qreg<1>
    qillr.CRz(%theta) %q0, %r0 : !qillr.qreg<1>, !qillr.qreg<1>
    qillr.CRy(%theta) %q1, %r1 : !qillr.qreg<1>, !qillr.qreg<1>
    qillr.CU1(%theta) %q4, %q2 : !qillr.qreg<1>, !qillr.qreg<1>
    qillr.CCX %q0, %r0, %q1 : !qillr.qreg<1>, !qillr.qreg<1>, !qillr.qreg<1>
    qillr.cswap %q0, %q4, %r1 : !qillr.qreg<1>, !qillr.qreg<1>, !qillr.qreg<1>
    qillr.swap %lhs, %rhs : !qillr.qreg<2>, !qillr.qreg<2>
    qillr.barrier %a, %b, %lhs, %a : !qillr.qreg<3>, !qillr.qreg<3>, !qillr.qreg<2>, !qillr.qreg<3>
    qillr.barrier %r, %r : !qillr.qreg<2>, !qillr.qreg<2>
    qillr.barrier %odd : !qillr.qreg<3>
    qillr.X %q0 : !qillr.qreg<1>
    qillr.CNOT %r0, %q2 : !qillr.qreg<1>, !qillr.qreg<1>
    qillr.dealloc %q : !qillr.qreg<6>
    qillr.dealloc %r : !qillr.qreg<2>
    return
  }
}

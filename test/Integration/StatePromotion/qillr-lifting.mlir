// RUN: %PYTHON %S/Inputs/qillr_lifting.py %s

module {
  func.func @example() {
    %theta = arith.constant 0.37 : f64
    %q = qillr.alloc : !qillr.qreg<6>
    %r = qillr.alloc : !qillr.qreg<2>
    %even = qillr.subview %q[0] [4] [2] : !qillr.qreg<6> -> !qillr.qreg<3>
    %reverse = qillr.subview %even[2] [0] [-1] : !qillr.qreg<3> -> !qillr.qreg<3>
    %r1 = qillr.subview %r[1] : !qillr.qreg<2> -> !qillr.qreg<1>
    %both = qillr.concat %r1, %reverse : (!qillr.qreg<1>, !qillr.qreg<3>) -> !qillr.qreg<4>
    %cross = qillr.subview %both[0] [2] : !qillr.qreg<4> -> !qillr.qreg<3>
    qillr.H %even : !qillr.qreg<3>
    qillr.Rz(%theta) %reverse : !qillr.qreg<3>
    qillr.X %cross : !qillr.qreg<3>
    qillr.H %r1 : !qillr.qreg<1>
    qillr.reset %r : !qillr.qreg<2>
    qillr.Z %even : !qillr.qreg<3>
    qillr.dealloc %q : !qillr.qreg<6>
    qillr.dealloc %r : !qillr.qreg<2>
    return
  }
}

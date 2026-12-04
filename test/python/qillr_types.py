# RUN: %PYTHON %s

import unittest

# These symbols are exported by native extensions without Python type stubs.
from mlir_quantum.dialects.qillr import QRegType, RRegType, register_dialect  # pyright: ignore[reportAttributeAccessIssue]
from mlir_quantum.ir import Attribute, Context, Module, Type  # pyright: ignore[reportAttributeAccessIssue]

with Context() as context:
    register_dialect(context)
    for type_class, mnemonic in ((QRegType, "qreg"), (RRegType, "rreg")):
        register = type_class.get(4)
        assert register.size == 4
        assert str(register) == f"!qillr.{mnemonic}<4>"
        assert register == Type.parse(str(register))
        assert register != type_class.get(2)
        for size in (0, -1):
            # Lit runs this script directly without a pytest dependency.
            with unittest.TestCase().assertRaisesRegex(  # noqa: PT027
                ValueError, "positive register extent"
            ):
                type_class.get(size)

    module = Module.parse(
        """module {
          %q = "qillr.alloc"() : () -> !qillr.qreg<4>
          %r = "qillr.ralloc"() : () -> !qillr.rreg<2>
        }"""
    )
    assert module.operation.verify()

    access = Attribute.parse("#qillr.range<start = 1, stop = 5, stride = 2>")
    assert str(access) == "#qillr.range<start = 1, stop = 5, stride = 2>"
    grouped = Module.parse(
        """module {
          %a = "qillr.alloc"() : () -> !qillr.qreg<8>
          %b = "qillr.alloc"() : () -> !qillr.qreg<4>
          %t = "qillr.alloc"() : () -> !qillr.qreg<6>
          "qillr.CNOT"(%a, %b, %t) <{
            operandSegmentSizes = array<i32: 2, 1>,
            controlAccesses = [#qillr.range<start = 1, stop = 5, stride = 2>,
                               #qillr.range<start = 0, stop = 2, stride = 1>]
          }> : (!qillr.qreg<8>, !qillr.qreg<4>, !qillr.qreg<6>) -> ()
        }"""
    )
    assert grouped.operation.verify()

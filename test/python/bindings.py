# RUN: %PYTHON %s
# Native extensions export these symbols without Python type stubs.
# pyright: reportAttributeAccessIssue=false

import unittest

from mlir_quantum.dialects import qillr, qpu
from mlir_quantum.ir import (
    AffineMapAttr,
    Context,
    InsertionPoint,
    Location,
    Module,
    Type,
)

# Exercise native Python type wrappers and exception translation. Dialect
# verification and transformations are covered by MLIR fixtures elsewhere.
for dialect, type_class, spelling, size_error in (
    (qillr, qillr.QRegType, "!qillr.qreg<4>", "positive register extent"),
    (qpu, qpu.MeasurementType, "!qpu.measurement<4>", "positive measurement size"),
):
    with Context() as context:
        dialect.register_dialect(context)
        wrapped = type_class.get(context=context, size=4)
        assert wrapped.size == 4
        assert str(wrapped) == spelling
        assert type_class(Type.parse(spelling)) == wrapped
        for size in (0, -1):
            with unittest.TestCase().assertRaisesRegex(ValueError, size_error):  # noqa: PT027
                type_class.get(context=context, size=size)

# Check the generated Python operation wrappers and their named accessors.
with Context() as context, Location.unknown():
    qillr.register_dialect(context)
    module = Module.create()
    singleton = qillr.QRegType.get(1)
    with InsertionPoint(module.body):
        control = qillr.AllocOp(singleton).result
        targets = qillr.AllocOp(qillr.QRegType.get(3)).result
        mapping = AffineMapAttr.parse("affine_map<(i) -> (0, i)>")
        broadcast = qillr.BroadcastOp([control, targets], mapping)
        body = broadcast.body.blocks.append(singleton, singleton)
        with InsertionPoint(body):
            gate = qillr.CNOTOp(body.arguments[0], body.arguments[1])
            qillr.YieldOp()
        release = qillr.DeallocOp(targets)
        qillr.DeallocOp(control)

    assert broadcast.access_map == mapping
    assert list(broadcast.inputs) == [control, targets]
    assert list(gate.operands) == list(body.arguments)
    assert release.input == targets
    assert module.operation.verify()

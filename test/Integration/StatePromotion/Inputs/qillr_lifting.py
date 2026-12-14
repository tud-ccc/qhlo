import cmath
import math
import re
import subprocess
import sys
from pathlib import Path

from mlir_quantum.dialects.qillr import register_dialect as register_qillr  # pyright: ignore[reportAttributeAccessIssue]
from mlir_quantum.dialects.quantum import register_dialect as register_quantum  # pyright: ignore[reportAttributeAccessIssue]
from mlir_quantum.ir import (
    Context,  # pyright: ignore[reportAttributeAccessIssue]
    FloatAttr,  # pyright: ignore[reportAttributeAccessIssue]
    IntegerAttr,  # pyright: ignore[reportAttributeAccessIssue]
    Module,  # pyright: ignore[reportAttributeAccessIssue]
)

SOURCE = Path(sys.argv[1]).read_text()


def extent(value):
    match = re.fullmatch(r"!(?:qillr.qreg|quantum.qubit)<(\d+)>", str(value.type))
    assert match is not None
    return int(match.group(1))


def apply_gate(name, amplitudes, angle):
    a, b = amplitudes
    match name:
        case "H":
            return ((a + b) / math.sqrt(2), (a - b) / math.sqrt(2))
        case "X":
            return (b, a)
        case "Z":
            return (a, -b)
        case "Rz":
            return (cmath.exp(-0.5j * angle) * a, cmath.exp(0.5j * angle) * b)
        case "reset":
            return (1 + 0j, 0j)
        case _:
            raise AssertionError(f"Unsupported gate in test executor: {name}")


def execute(module, mutable):
    # This fixture contains only unary gates, so per-qubit amplitudes exactly
    # represent its state. QILLR updates locations; Quantum constructs new values.
    values = {}
    constants = {}
    storage = []
    observed = []
    function = next(iter(module.body.operations)).operation
    for view in function.regions[0].blocks[0].operations:
        op = view.operation
        name = op.name
        if name == "arith.constant":
            constants[op.results[0]] = FloatAttr(op.attributes["value"]).value
        elif name.endswith(".alloc"):
            locations = list(range(len(storage), len(storage) + extent(op.results[0])))
            storage.extend([(1 + 0j, 0j)] * len(locations))
            values[op.results[0]] = locations if mutable else [(i, storage[i]) for i in locations]
        elif name == "qillr.subview":
            start, stop, stride = (IntegerAttr(op.attributes[key]).value for key in ("start", "stop", "stride"))
            size = abs(stop - start) // abs(stride) + 1
            parent = values[op.operands[0]]
            values[op.results[0]] = [parent[start + i * stride] for i in range(size)]
        elif name in ("qillr.concat", "quantum.merge"):
            values[op.results[0]] = [item for operand in op.operands for item in values[operand]]
        elif name == "quantum.split":
            remaining = values[op.operands[0]]
            offset = 0
            for result in op.results:
                count = extent(result)
                values[result] = remaining[offset : offset + count]
                offset += count
            assert offset == len(remaining)
        elif name.endswith(".dealloc"):
            selected = values[op.operands[0]]
            observed.append([(i, storage[i]) for i in selected] if mutable else selected)
        elif name == "func.return":
            pass
        else:
            gate = name.split(".")[1]
            angle = constants[op.operands[1]] if len(op.operands) > 1 else 0
            selected = values[op.operands[0]]
            if mutable:
                for location in selected:
                    storage[location] = apply_gate(gate, storage[location], angle)
            else:
                values[op.results[0]] = [(i, apply_gate(gate, state, angle)) for i, state in selected]
    return observed


lifted = subprocess.run(
    ["quantum-opt", "--convert-qillr-to-quantum", "--quantum-verify-linearity"],
    input=SOURCE,
    text=True,
    capture_output=True,
    check=True,
).stdout
round_trip = subprocess.run(
    ["quantum-opt", "--convert-quantum-to-qillr"], input=lifted, text=True, capture_output=True, check=True
).stdout

with Context() as context:
    register_qillr(context)
    register_quantum(context)
    expected = execute(Module.parse(SOURCE), mutable=True)
    for result, mutable in [(lifted, False), (round_trip, True)]:
        module = Module.parse(result)
        assert module.operation.verify()
        actual = execute(module, mutable)
        assert len(actual) == len(expected)
        for original, rewritten in zip(expected, actual, strict=True):
            assert len(original) == len(rewritten)
            for (i, state), (j, other) in zip(original, rewritten, strict=True):
                assert i == j
                assert all(abs(a - b) < 1e-12 for a, b in zip(state, other, strict=True))

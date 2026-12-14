import cmath
import math
import re
import subprocess
import sys
from collections import Counter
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


def is_reference(value):
    return str(value.type).startswith(("!qillr.qreg<", "!quantum.qubit<"))


def apply_matrix(state, controls, target, matrix):
    mask = 1 << target
    for i in range(len(state)):
        if i & mask or not all(i & (1 << control) for control in controls):
            continue
        a, b = state[i], state[i | mask]
        state[i] = matrix[0][0] * a + matrix[0][1] * b
        state[i | mask] = matrix[1][0] * a + matrix[1][1] * b


def apply_lane(state, name, qubits, angle):
    # Dense amplitudes retain entanglement across independently threaded wires.
    if name in ("swap", "cswap"):
        lhs, rhs = qubits[-2:]
        controls = qubits[:-2]
        for i in range(len(state)):
            if i & (1 << lhs) or not i & (1 << rhs):
                continue
            if all(i & (1 << control) for control in controls):
                other = i ^ (1 << lhs) ^ (1 << rhs)
                state[i], state[other] = state[other], state[i]
        return
    match name:
        case "h":
            scale = 1 / math.sqrt(2)
            matrix = ((scale, scale), (scale, -scale))
        case "x" | "cnot" | "ccx":
            matrix = ((0, 1), (1, 0))
        case "cz":
            matrix = ((1, 0), (0, -1))
        case "rz" | "crz":
            matrix = ((cmath.exp(-0.5j * angle), 0), (0, cmath.exp(0.5j * angle)))
        case "cry":
            c, s = math.cos(angle / 2), math.sin(angle / 2)
            matrix = ((c, -s), (s, c))
        case "cu1":
            matrix = ((1, 0), (0, cmath.exp(1j * angle)))
        case _:
            raise AssertionError(f"Unsupported gate: {name}")
    apply_matrix(state, qubits[:-1], qubits[-1], matrix)


def execute(module, mutable):
    values, constants = {}, {}
    versions = []
    state = [1 + 0j]
    barriers, releases, gates = [], [], Counter()

    def locations(operand):
        if mutable:
            return values[operand]
        tokens = values[operand]
        assert all(version == versions[i] for i, version in tokens), "stale Quantum state"
        return [i for i, _ in tokens]

    function = next(iter(module.body.operations)).operation
    for view in function.regions[0].blocks[0].operations:
        op = view.operation
        name = op.name
        if name == "arith.constant":
            constants[op.results[0]] = FloatAttr(op.attributes["value"]).value
        elif name.endswith(".alloc"):
            size = extent(op.results[0])
            selected = list(range(len(versions), len(versions) + size))
            versions.extend([0] * size)
            state.extend([0j] * ((len(state) << size) - len(state)))
            values[op.results[0]] = selected if mutable else [(i, 0) for i in selected]
        elif name == "qillr.subview":
            start, stop, stride = (IntegerAttr(op.attributes[key]).value for key in ("start", "stop", "stride"))
            size = abs(stop - start) // abs(stride) + 1
            parent = values[op.operands[0]]
            values[op.results[0]] = [parent[start + i * stride] for i in range(size)]
        elif name in ("qillr.concat", "quantum.merge"):
            values[op.results[0]] = [item for operand in op.operands for item in values[operand]]
        elif name == "quantum.split":
            source = values[op.operands[0]]
            offset = 0
            for result in op.results:
                size = extent(result)
                values[result] = source[offset : offset + size]
                offset += size
            assert offset == len(source)
        elif name.endswith(".dealloc"):
            releases.append(locations(op.operands[0]))
        elif name == "func.return":
            pass
        else:
            gate = name.split(".")[1].lower()
            groups = [locations(operand) for operand in op.operands if is_reference(operand)]
            selected = [i for group in groups for i in group]
            if gate == "barrier":
                barriers.append(sorted(set(selected)))
            else:
                assert len(selected) == len(set(selected))
                angles = [constants[operand] for operand in op.operands if not is_reference(operand)]
                angle = angles[0] if angles else 0
                for lane in zip(*groups, strict=True):
                    apply_lane(state, gate, lane, angle)
            gates[gate] += 1
            if not mutable:
                assert len(selected) == len(set(selected)), "duplicated Quantum state"
                assert len(op.results) == len(groups)
                for i in selected:
                    versions[i] += 1
                for result, group in zip(op.results, groups, strict=True):
                    values[result] = [(i, versions[i]) for i in group]
    assert abs(sum(abs(a) ** 2 for a in state) - 1) < 1e-12
    return state, barriers, releases, gates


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
    expected, barriers, releases, gates = execute(Module.parse(SOURCE), mutable=True)
    for result, mutable in [(lifted, False), (round_trip, True)]:
        module = Module.parse(result)
        assert module.operation.verify()
        actual, actual_barriers, actual_releases, actual_gates = execute(module, mutable)
        assert actual_barriers == barriers
        assert actual_releases == releases
        assert actual_gates == gates, "each source action must be emitted once"
        assert len(actual) == len(expected)
        assert all(abs(a - b) < 1e-12 for a, b in zip(expected, actual, strict=True))

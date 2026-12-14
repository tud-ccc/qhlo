import re
import subprocess
import sys
from collections import Counter
from pathlib import Path

from mlir_quantum.dialects.qillr import register_dialect as register_qillr  # pyright: ignore[reportAttributeAccessIssue]
from mlir_quantum.dialects.qpu import register_dialect as register_qpu  # pyright: ignore[reportAttributeAccessIssue]
from mlir_quantum.dialects.quantum import register_dialect as register_quantum  # pyright: ignore[reportAttributeAccessIssue]
from mlir_quantum.ir import (  # pyright: ignore[reportAttributeAccessIssue]
    Context,  # pyright: ignore[reportAttributeAccessIssue]
    DenseI64ArrayAttr,  # pyright: ignore[reportAttributeAccessIssue]
    DenseIntElementsAttr,  # pyright: ignore[reportAttributeAccessIssue]
    IntegerAttr,  # pyright: ignore[reportAttributeAccessIssue]
    Module,  # pyright: ignore[reportAttributeAccessIssue]
    StringAttr,  # pyright: ignore[reportAttributeAccessIssue]
)

SOURCE = Path(sys.argv[1]).read_text()


def extent(value):
    match = re.search(r"<(\d+)(?:xi1)?>", str(value.type))
    assert match, str(value.type)
    return int(match[1])


def execute(block):
    # These deterministic basis-state programs exercise initialization, partial
    # classical writes, logical measurement order, and immutable outcomes.
    values = {}
    qubits = []
    counts = Counter()
    for op in block.operations:
        name = op.operation.name
        operands = list(op.operands)
        results = list(op.results)
        if name == "arith.constant":
            attribute = op.attributes["value"]
            values[results[0]] = (
                list(DenseIntElementsAttr(attribute))
                if str(results[0].type).startswith("tensor<")
                else IntegerAttr(attribute).value
            )
        elif name == "arith.xori":
            values[results[0]] = values[operands[0]] ^ values[operands[1]]
        elif name == "memref.alloc":
            values[results[0]] = [None] * extent(results[0])
        elif name == "memref.store":
            values[operands[1]][values[operands[2]]] = values[operands[0]]
        elif name == "memref.load":
            value = values[operands[0]][values[operands[1]]]
            assert value is not None, "read of an uninitialized classical bit"
            values[results[0]] = value
        elif name in ("qillr.alloc", "quantum.alloc"):
            size = extent(results[0])
            values[results[0]] = list(range(len(qubits), len(qubits) + size))
            qubits.extend([None] * size)
            counts["alloc"] += 1
        elif name == "qillr.subview":
            start, stop, stride = (IntegerAttr(op.attributes[key]).value for key in ("start", "stop", "stride"))
            size = abs(stop - start) // abs(stride) + 1
            values[results[0]] = [values[operands[0]][start + i * stride] for i in range(size)]
        elif name in ("quantum.merge", "qillr.concat"):
            values[results[0]] = [index for operand in operands for index in values[operand]]
        elif name == "quantum.split":
            offset = 0
            for result in results:
                size = extent(result)
                values[result] = values[operands[0]][offset : offset + size]
                offset += size
            assert offset == len(values[operands[0]])
        elif name in ("qillr.reset", "quantum.reset", "qillr.X", "quantum.X"):
            selected = values[operands[0]]
            for index in selected:
                if name.endswith("reset"):
                    qubits[index] = 0
                else:
                    assert qubits[index] is not None
                    qubits[index] ^= 1
            if results:
                values[results[0]] = selected
            counts[name.split(".")[1]] += 1
        elif name in ("qillr.measure", "quantum.measure"):
            selected = values[operands[0]]
            outcome = [qubits[index] for index in selected]
            assert None not in outcome
            values[results[0]] = outcome
            if len(results) == 2:
                values[results[1]] = selected
            counts["measure"] += 1
        elif name == "qpu.to_bits":
            values[results[0]] = list(values[operands[0]])
        elif name == "tensor.insert_slice":
            offset = list(DenseI64ArrayAttr(op.attributes["static_offsets"]))[0]
            stride = list(DenseI64ArrayAttr(op.attributes["static_strides"]))[0]
            size = list(DenseI64ArrayAttr(op.attributes["static_sizes"]))[0]
            updated = list(values[operands[1]])
            assert len(values[operands[0]]) == size
            for i, bit in enumerate(values[operands[0]]):
                updated[offset + i * stride] = bit
            values[results[0]] = updated
        elif name == "tensor.extract":
            values[results[0]] = values[operands[0]][values[operands[1]]]
        elif name in ("qillr.dealloc", "quantum.dealloc"):
            counts["dealloc"] += 1
        elif name in ("func.return", "qpu.return"):
            return [values[value] for value in operands], counts
        else:
            raise AssertionError(f"Unsupported operation in test executor: {name}")
    raise AssertionError("Missing return")


def run_program(source):
    module = Module.parse(source)
    assert module.operation.verify()
    functions = {}
    for op in module.body.operations:
        if op.operation.name == "qpu.module":
            for circuit in op.regions[0].blocks[0].operations:
                functions[StringAttr(circuit.attributes["sym_name"]).value] = execute(circuit.regions[0].blocks[0])
        else:
            functions[StringAttr(op.attributes["sym_name"]).value] = execute(op.regions[0].blocks[0])
    return functions


lifted = subprocess.run(
    ["quantum-opt", "--convert-qillr-to-quantum", "--quantum-verify-linearity"],
    input=SOURCE,
    text=True,
    capture_output=True,
    check=True,
).stdout
lowered = subprocess.run(
    ["quantum-opt", "--convert-quantum-to-qillr"], input=lifted, text=True, capture_output=True, check=True
).stdout

with Context() as context:
    register_qillr(context)
    register_quantum(context)
    register_qpu(context)
    expected = run_program(SOURCE)
    assert expected["flags"][0] == [[0, 0, 0, 0]]
    assert expected["classical_snapshot"][0] == [[0, 1, 0, 1], [0, 0, 0, 1]]
    assert expected["late_reads"][0] == [[0, 1], [0, 0]]
    assert run_program(lifted) == expected
    assert run_program(lowered) == expected

//===- Ops.td - QILLR dialect ops ----------------------*- tablegen -*-===//
//
// This is the definitions file for the QILLR dialect ops.
//
//===----------------------------------------------------------------------===//

#ifndef QILLR_OPS
#define QILLR_OPS

include "mlir/IR/EnumAttr.td"
//include "mlir/IR/OpAsmInterface.td"
include "mlir/IR/SymbolInterfaces.td"
include "mlir/Interfaces/CallInterfaces.td"
include "mlir/Interfaces/ControlFlowInterfaces.td"
include "mlir/Interfaces/FunctionInterfaces.td"
include "mlir/Interfaces/InferTypeOpInterface.td"
include "mlir/Interfaces/MemorySlotInterfaces.td"
include "mlir/Interfaces/SideEffectInterfaces.td"
include "mlir/Interfaces/ViewLikeInterface.td"
include "quantum-mlir/Dialect/QILLR/IR/QILLRBase.td"
include "quantum-mlir/Dialect/QILLR/IR/QILLRTypes.td"
include "mlir/IR/BuiltinTypes.td"

//===----------------------------------------------------------------------===//
// QILLR device operations.
//===----------------------------------------------------------------------===//
def QILLR_InitOp : QILLR_Op<"init">{
  let assemblyFormat = "attr-dict";
  let summary = "Initializes the quantum runtime.";
  let description = [{ Lowers to `__quantum__rt__initialize` with a null argument. }];
}

def QILLR_SeedOp : QILLR_Op<"seed">{
  let assemblyFormat = "$seed attr-dict";
  let summary = "Set a seed for deterministic measurements.";
  let description = [{  }];
 let arguments = (ins I64:$seed);
}

//===----------------------------------------------------------------------===//
// QILLR memory operations.
//===----------------------------------------------------------------------===//
def QILLR_AllocOp : Memory_Op<"alloc", [MemoryEffects<[MemAlloc<DefaultResource>]>]> {
  let assemblyFormat = "attr-dict `:` qualified(type($result))";
  let summary = "Allocates a qubit register.";
  let description = [{ Allocates and owns the qubit locations referenced by the result. }];

  let results = (outs QILLR_QRegType:$result);
}

def QILLR_AllocResultOp : Memory_Op<"ralloc", [MemoryEffects<[MemAlloc<DefaultResource>]>]> {
  let assemblyFormat = "attr-dict `:` qualified(type($result))";
  let summary = "Allocates a measurement result register.";
  let description = [{ Allocates and owns the mutable result locations referenced by the result. }];

  let results = (outs QILLR_RRegType:$result);
}

def QILLR_SubviewOp : QILLR_Op<"subview", [
    Pure,
    AllTypeIDsMatch<["source", "result"]>,
    DeclareOpInterfaceMethods<ViewLikeOpInterface>]
  > {
  let summary = "Select a constant strided view of register storage";
  let description = [{
    Result element i aliases source element offset + i * stride. The size is
    positive, stride is nonzero, and all selected indices are in bounds.
    Source and result have the same register kind; the result extent is size.
    Construction neither allocates nor transfers ownership of storage.
    Size and stride default to one; trailing default parameters may be omitted.
  }];
  let arguments = (ins QILLR_RegisterRef:$source,
      I64Attr:$offset, DefaultValuedAttr<I64Attr, "1">:$size,
      DefaultValuedAttr<I64Attr, "1">:$stride);
  let results = (outs QILLR_RegisterRef:$result);
  let assemblyFormat = [{
    $source `[` $offset `]` custom<SubviewShape>($size, $stride)
    attr-dict `:` qualified(type($source)) `->` qualified(type($result))
  }];
  let hasVerifier = 1;
}

def QILLR_ConcatOp : QILLR_Op<"concat", [
    Pure,
    AllTypeIDsVariadicMatch<"inputs", "result">]
  > {
  let summary = "Concatenate ordered register references without copying";
  let description = [{
    Operands are a nonempty sequence of references of the result register kind.
    The result extent is their checked sum. Locations retain operand order and
    must not contain provable duplicates, including through nested views.
    Construction neither allocates nor transfers ownership of storage.
    Distinct block arguments may alias; the verifier does not prove external
    references disjoint.
  }];
  let arguments = (ins Variadic<QILLR_RegisterRef>:$inputs);
  let results = (outs QILLR_RegisterRef:$result);
  let assemblyFormat = [{
    $inputs attr-dict `:` functional-type($inputs, $result)
  }];
  let hasVerifier = 1;
}

def QILLR_ShowStateOp : Memory_Op<"show_state", [MemoryEffects<[MemRead]>]> {
  let assemblyFormat = "attr-dict";
  let summary = "Show the internal state of the simulator.";
  let description = [{  }];
}

//===----------------------------------------------------------------------===//
// Single qubit gate operations.
//===----------------------------------------------------------------------===//
// Custom assembly prints each logical operand as a register or parenthesized
// register group. Brackets select [index] or [start:stride:stop]; stop is
// inclusive, and [start:stop] is accepted as stride-one shorthand. Parameters
// precede register groups in parentheses. The trailing type list describes
// backing registers in physical operand order; angle operands are always f64.
//
// Register operand groups are ordered concatenations of backing registers.
// A missing <role>Accesses list selects each whole register; an explicit list
// has one entry per backing register: an index-typed integer selects a scalar,
// RangeAttr selects an inclusive progression, and UnitAttr selects a whole
// register. Only a single scalar selection broadcasts to another operand's
// extent; a range of length one remains a register selection. Logical register
// selections must have equal extents and contain distinct storage locations.
// The legacy optional index properties remain single-register scalar shorthand
// and cannot be combined with an access list for the same role.
//
class PrimitiveGate_Op<string mnemonic, list<Trait> traits = [MemoryEffects<[MemRead, MemWrite]>]>
    : Gate_Op<mnemonic, traits>{
  // Declare a mnemonic field so that derived definitions can override it.
  let builders = [OpBuilder<(ins
    "ValueRange":$input,
    CArg<"std::optional<int64_t>", "std::nullopt">:$index
  ), [{
    build($_builder, $_state, input, index, nullptr);
  }]>];
  let assemblyFormat = [{
    custom<RegisterAccess>($input, $inputAccesses, $index)
    `` custom<AccessAttrs>(attr-dict, "{\"inputAccesses\", \"index\"}") `:`
    type($input)
  }];
  let hasVerifier = 1;
  let arguments = (ins
    Arg<Variadic<QILLR_QRegType>, "", [MemReadAt<0, FullEffect>, MemWriteAt<1, FullEffect>]>:$input,
    OptionalProp<I64Prop>:$index,
    OptionalAttr<ArrayAttr>:$inputAccesses
  );
}

def QILLR_HOp : PrimitiveGate_Op<"H"> {
  let summary = "Hadamard gate operation";
  let description = [{
    The Hadamard gate creates an equal superposition of states.
  }];
}

def QILLR_XOp : PrimitiveGate_Op<"X"> {
  let summary = "X gate operation";
  let description = [{
    The X gate negates a qubit value.
  }];
}

def QILLR_ZOp : PrimitiveGate_Op<"Z"> {
  let summary = "Z gate operation";
  let description = [{
    The Z gate negates a qubit value.
  }];
}

def QILLR_YOp : PrimitiveGate_Op<"Y"> {
  let summary = "Y gate operation";
  let description = [{
    The Y gate negates a qubit value.
  }];
}


def QILLR_SOp : PrimitiveGate_Op<"S"> {
  let summary = "S gate operation";
  let description = [{ Phase gate (√Z). }];
}

def QILLR_SXOp : PrimitiveGate_Op<"SX"> {
  let summary = "SX gate operation";
  let description = [{ SX. }];
}

def QILLR_SdgOp : PrimitiveGate_Op<"Sdg"> {
  let summary = "S-dagger gate operation";
  let description = [{ Adjoint of the S gate. }];
}

def QILLR_TOp : PrimitiveGate_Op<"T"> {
  let summary = "T gate operation";
  let description = [{ T gate (π/8 gate). }];
}

def QILLR_TdgOp : PrimitiveGate_Op<"Tdg"> {
  let summary = "T-dagger gate operation";
  let description = [{ Adjoint of the T gate. }];
}

def QILLR_IdOp : PrimitiveGate_Op<"Id"> {
  let summary = "Identity gate operation";
  let description = [{ Identitiy. }];
}

//===----------------------------------------------------------------------===//
// Two qubit gate operations.
//===----------------------------------------------------------------------===//
class ControlledGate_Op<string mnemonic, list<Trait> traits = [MemoryEffects<[MemRead, MemWrite]>]>
    : Gate_Op<mnemonic, !listconcat(traits, [AttrSizedOperandSegments])>{
  // Declare a mnemonic field so that derived definitions can override it.
  let builders = [OpBuilder<(ins
    "ValueRange":$control,
    "ValueRange":$target,
    CArg<"std::optional<int64_t>", "std::nullopt">:$controlIndex,
    CArg<"std::optional<int64_t>", "std::nullopt">:$targetIndex
  ), [{
    build($_builder, $_state, control, target, controlIndex, targetIndex, nullptr, nullptr);
  }]>];
  let assemblyFormat = [{
    custom<RegisterAccess>($control, $controlAccesses, $controlIndex) `,`
    custom<RegisterAccess>($target, $targetAccesses, $targetIndex)
    `` custom<AccessAttrs>(attr-dict, "{\"controlAccesses\", \"controlIndex\", \"targetAccesses\", \"targetIndex\"}") `:`
    custom<RegisterTypes>(type($control), type($target), ref($control), ref($target))
  }];
  let hasVerifier = 1;
  let arguments = (ins
    Arg<Variadic<QILLR_QRegType>, "", [MemReadAt<0, FullEffect>, MemWriteAt<1, FullEffect>]>:$control,
    Arg<Variadic<QILLR_QRegType>, "", [MemReadAt<0, FullEffect>, MemWriteAt<1, FullEffect>]>:$target,
    OptionalProp<I64Prop>:$controlIndex,
    OptionalProp<I64Prop>:$targetIndex,
    OptionalAttr<ArrayAttr>:$controlAccesses,
    OptionalAttr<ArrayAttr>:$targetAccesses
  );
}

def QILLR_CNOTOp : ControlledGate_Op<"CNOT"> {
  let summary = "CNOT gate operation";
  let description = [{
    The controlled-NOT (CNOT) gate flips the target qubit if the control qubit is in the |1> state.
  }];

}

def QILLR_CZOp : ControlledGate_Op<"Cz"> {
  let summary = "CZ gate operation";
  let description = [{
    The controlled-Z (CZ) gate
  }];
}

def QILLR_SwapOp : Gate_Op<"swap", [MemoryEffects<[MemRead, MemWrite]>, AttrSizedOperandSegments]> {
  let summary = "Swap gate operation";
  let description = [{
    The swap gate exchanges the quantum states of two qubits.
  }];
  let builders = [OpBuilder<(ins
    "ValueRange":$lhs,
    "ValueRange":$rhs,
    CArg<"std::optional<int64_t>", "std::nullopt">:$lhsIndex,
    CArg<"std::optional<int64_t>", "std::nullopt">:$rhsIndex
  ), [{
    build($_builder, $_state, lhs, rhs, lhsIndex, rhsIndex, nullptr, nullptr);
  }]>];
  let assemblyFormat = [{
    custom<RegisterAccess>($lhs, $lhsAccesses, $lhsIndex) `,`
    custom<RegisterAccess>($rhs, $rhsAccesses, $rhsIndex)
    `` custom<AccessAttrs>(attr-dict, "{\"lhsAccesses\", \"lhsIndex\", \"rhsAccesses\", \"rhsIndex\"}") `:`
    custom<RegisterTypes>(type($lhs), type($rhs), ref($lhs), ref($rhs))
  }];
  let hasVerifier = 1;
  let arguments = (ins
    Arg<Variadic<QILLR_QRegType>, "", [MemReadAt<0, FullEffect>, MemWriteAt<1, FullEffect>]>:$lhs,
    Arg<Variadic<QILLR_QRegType>, "", [MemReadAt<0, FullEffect>, MemWriteAt<1, FullEffect>]>:$rhs,
    OptionalProp<I64Prop>:$lhsIndex,
    OptionalProp<I64Prop>:$rhsIndex,
    OptionalAttr<ArrayAttr>:$lhsAccesses,
    OptionalAttr<ArrayAttr>:$rhsAccesses
  );
}

//===----------------------------------------------------------------------===//
// Parametric single qubit gate operations.
//===----------------------------------------------------------------------===//
class RotationGate_Op<string mnemonic, list<Trait> traits = [MemoryEffects<[MemRead, MemWrite]>]>
    : Gate_Op<mnemonic, traits>{
  // Declare a mnemonic field so that derived definitions can override it.
  let builders = [OpBuilder<(ins
    "ValueRange":$input,
    "Value":$angle,
    CArg<"std::optional<int64_t>", "std::nullopt">:$index
  ), [{
    build($_builder, $_state, input, angle, index, nullptr);
  }]>];
  let assemblyFormat = [{
    `(` $angle `)` custom<RegisterAccess>($input, $inputAccesses, $index)
    `` custom<AccessAttrs>(attr-dict, "{\"inputAccesses\", \"index\"}") `:`
    type($input)
  }];
  let hasVerifier = 1;
  let arguments = (ins
    Arg<Variadic<QILLR_QRegType>, "", [MemReadAt<0, FullEffect>, MemWriteAt<1, FullEffect>]>:$input,
    F64:$angle,
    OptionalProp<I64Prop>:$index,
    OptionalAttr<ArrayAttr>:$inputAccesses
  );
}

def QILLR_RxOp : RotationGate_Op<"Rx"> {
  let summary = "Rx gate operation";
  let description = [{
    The X gate negates a qubit value.
  }];
}

// Rz: a single-qubit rotation with an angle parameter.
def QILLR_RzOp : RotationGate_Op<"Rz"> {
  let summary = "Rz gate operation";
  let description = [{
    The Rz gate rotates a qubit around the Z-axis by a specified angle.
  }];
}

// Ry: a single-qubit rotation with an angle parameter.
def QILLR_RyOp : RotationGate_Op<"Ry"> {
  let summary = "Ry gate operation";
  let description = [{
    The Ry gate rotates a qubit around the Y-axis by a specified angle.
  }];
}

def QILLR_PhaseOp : RotationGate_Op<"P"> {
  let summary = "Phase gate operation";
  let description = [{ Phase gate with rotation around Z axis. }];
}

// U: a universal single-qubit gate with three angles.
def QILLR_U3Op : Gate_Op<"U3", [MemoryEffects<[MemRead, MemWrite]>]> {
  let summary = "U gate operation";
  let description = [{
    The U gate is a universal single-qubit gate that can represent any single-qubit operation.
  }];
  let builders = [OpBuilder<(ins
    "ValueRange":$input,
    "Value":$theta,
    "Value":$phi,
    "Value":$lambda,
    CArg<"std::optional<int64_t>", "std::nullopt">:$index
  ), [{
    build($_builder, $_state, input, theta, phi, lambda, index, nullptr);
  }]>];
  let assemblyFormat = [{
    `(` $theta `,` $phi `,` $lambda `)` custom<RegisterAccess>($input, $inputAccesses, $index)
    `` custom<AccessAttrs>(attr-dict, "{\"inputAccesses\", \"index\"}") `:`
    type($input)
  }];
  let hasVerifier = 1;
  let arguments = (ins
    Arg<Variadic<QILLR_QRegType>, "", [MemReadAt<0, FullEffect>, MemWriteAt<1, FullEffect>]>:$input,
    F64:$theta,
    F64:$phi,
    F64:$lambda,
    OptionalProp<I64Prop>:$index,
    OptionalAttr<ArrayAttr>:$inputAccesses
  );
}

def QILLR_U2Op : Gate_Op<"U2", [MemoryEffects<[MemRead, MemWrite]>]> {
  let summary = "U2 gate operation";
  let description = [{ A single-qubit gate with two parameters φ and λ. Equivalent to U3(π/2, φ, λ). }];
  let builders = [OpBuilder<(ins
    "ValueRange":$input,
    "Value":$phi,
    "Value":$lambda,
    CArg<"std::optional<int64_t>", "std::nullopt">:$index
  ), [{
    build($_builder, $_state, input, phi, lambda, index, nullptr);
  }]>];
  let assemblyFormat = [{
    `(` $phi `,` $lambda `)` custom<RegisterAccess>($input, $inputAccesses, $index)
    `` custom<AccessAttrs>(attr-dict, "{\"inputAccesses\", \"index\"}") `:`
    type($input)
  }];
  let hasVerifier = 1;
  let arguments = (ins
    Arg<Variadic<QILLR_QRegType>, "", [MemReadAt<0, FullEffect>, MemWriteAt<1, FullEffect>]>:$input,
    F64:$phi,
    F64:$lambda,
    OptionalProp<I64Prop>:$index,
    OptionalAttr<ArrayAttr>:$inputAccesses
  );
}

def QILLR_U1Op : Gate_Op<"U1", [MemoryEffects<[MemRead, MemWrite]>]> {
  let summary = "U1 gate operation";
  let description = [{ A single-parameter unitary gate for phase rotation. Equivalent to Rz(λ). }];
  let builders = [OpBuilder<(ins
    "ValueRange":$input,
    "Value":$lambda,
    CArg<"std::optional<int64_t>", "std::nullopt">:$index
  ), [{
    build($_builder, $_state, input, lambda, index, nullptr);
  }]>];
  let assemblyFormat = [{
    `(` $lambda `)` custom<RegisterAccess>($input, $inputAccesses, $index)
    `` custom<AccessAttrs>(attr-dict, "{\"inputAccesses\", \"index\"}") `:`
    type($input)
  }];
  let hasVerifier = 1;
  let arguments = (ins
    Arg<Variadic<QILLR_QRegType>, "", [MemReadAt<0, FullEffect>, MemWriteAt<1, FullEffect>]>:$input,
    F64:$lambda,
    OptionalProp<I64Prop>:$index,
    OptionalAttr<ArrayAttr>:$inputAccesses
  );
}

//===----------------------------------------------------------------------===//
// Controlled Parametric two qubit gate operations.
//===----------------------------------------------------------------------===//
class ControlledRotationGate_Op<string mnemonic, list<Trait> traits = [MemoryEffects<[MemRead, MemWrite]>]>
    : Gate_Op<mnemonic, !listconcat(traits, [AttrSizedOperandSegments])>{
  // Declare a mnemonic field so that derived definitions can override it.
  let builders = [OpBuilder<(ins
    "ValueRange":$control,
    "ValueRange":$target,
    "Value":$angle,
    CArg<"std::optional<int64_t>", "std::nullopt">:$controlIndex,
    CArg<"std::optional<int64_t>", "std::nullopt">:$targetIndex
  ), [{
    build($_builder, $_state, control, target, angle, controlIndex, targetIndex, nullptr, nullptr);
  }]>];
  let assemblyFormat = [{
    `(` $angle `)` custom<RegisterAccess>($control, $controlAccesses, $controlIndex) `,`
    custom<RegisterAccess>($target, $targetAccesses, $targetIndex)
    `` custom<AccessAttrs>(attr-dict, "{\"controlAccesses\", \"controlIndex\", \"targetAccesses\", \"targetIndex\"}") `:`
    custom<RegisterTypes>(type($control), type($target), ref($control), ref($target))
  }];
  let hasVerifier = 1;
  let arguments = (ins
    Arg<Variadic<QILLR_QRegType>, "", [MemReadAt<0, FullEffect>, MemWriteAt<1, FullEffect>]>:$control,
    Arg<Variadic<QILLR_QRegType>, "", [MemReadAt<0, FullEffect>, MemWriteAt<1, FullEffect>]>:$target,
    F64:$angle,
    OptionalProp<I64Prop>:$controlIndex,
    OptionalProp<I64Prop>:$targetIndex,
    OptionalAttr<ArrayAttr>:$controlAccesses,
    OptionalAttr<ArrayAttr>:$targetAccesses
  );
}

def QILLR_CRzOp : ControlledRotationGate_Op<"CRz"> {
  let summary = "Controlled-Rz gate";
  let description = [{ Applies a Z rotation conditioned on the control qubit. }];
}

def QILLR_CRyOp : ControlledRotationGate_Op<"CRy"> {
  let summary = "Controlled-Ry gate";
  let description = [{ Applies a Y rotation conditioned on the control qubit. }];
}

def QILLR_CU1Op : ControlledRotationGate_Op<"CU1"> {
  let summary = "Controlled-U1 gate";
  let description = [{
    The controlled-U1 (CU1) gate
  }];
}

//===----------------------------------------------------------------------===//
// Multiqubit/Universal/Custom gate operations.
//===----------------------------------------------------------------------===//
def QILLR_CCXOp : Gate_Op<"CCX", [MemoryEffects<[MemRead, MemWrite]>, AttrSizedOperandSegments]> {
  let summary = "Toffoli (CCX) gate";
  let description = [{ Controlled-controlled-X gate. Flips target if both controls are |1>. }];
  let builders = [OpBuilder<(ins
    "ValueRange":$control1,
    "ValueRange":$control2,
    "ValueRange":$target,
    CArg<"std::optional<int64_t>", "std::nullopt">:$control1Index,
    CArg<"std::optional<int64_t>", "std::nullopt">:$control2Index,
    CArg<"std::optional<int64_t>", "std::nullopt">:$targetIndex
  ), [{
    build($_builder, $_state, control1, control2, target, control1Index, control2Index, targetIndex, nullptr, nullptr, nullptr);
  }]>];
  let assemblyFormat = [{
    custom<RegisterAccess>($control1, $control1Accesses, $control1Index) `,`
    custom<RegisterAccess>($control2, $control2Accesses, $control2Index) `,`
    custom<RegisterAccess>($target, $targetAccesses, $targetIndex)
    `` custom<AccessAttrs>(attr-dict, "{\"control1Accesses\", \"control1Index\", \"control2Accesses\", \"control2Index\", \"targetAccesses\", \"targetIndex\"}") `:`
    custom<RegisterTypes>(type($control1), type($control2), type($target), ref($control1), ref($control2), ref($target))
  }];
  let hasVerifier = 1;
  let arguments = (ins
    Arg<Variadic<QILLR_QRegType>, "", [MemReadAt<0, FullEffect>, MemWriteAt<1, FullEffect>]>:$control1,
    Arg<Variadic<QILLR_QRegType>, "", [MemReadAt<0, FullEffect>, MemWriteAt<1, FullEffect>]>:$control2,
    Arg<Variadic<QILLR_QRegType>, "", [MemReadAt<0, FullEffect>, MemWriteAt<1, FullEffect>]>:$target,
    OptionalProp<I64Prop>:$control1Index,
    OptionalProp<I64Prop>:$control2Index,
    OptionalProp<I64Prop>:$targetIndex,
    OptionalAttr<ArrayAttr>:$control1Accesses,
    OptionalAttr<ArrayAttr>:$control2Accesses,
    OptionalAttr<ArrayAttr>:$targetAccesses
  );
}

def QILLR_CSwapOp : Gate_Op<"cswap", [MemoryEffects<[MemRead, MemWrite]>, AttrSizedOperandSegments]> {
  let summary = "Controlled-swap gate operation";
  let description = [{
    The controlled-swap gate exchanges the quantum states of two qubits.
  }];
  let builders = [OpBuilder<(ins
    "ValueRange":$control,
    "ValueRange":$lhs,
    "ValueRange":$rhs,
    CArg<"std::optional<int64_t>", "std::nullopt">:$controlIndex,
    CArg<"std::optional<int64_t>", "std::nullopt">:$lhsIndex,
    CArg<"std::optional<int64_t>", "std::nullopt">:$rhsIndex
  ), [{
    build($_builder, $_state, control, lhs, rhs, controlIndex, lhsIndex, rhsIndex, nullptr, nullptr, nullptr);
  }]>];
  let assemblyFormat = [{
    custom<RegisterAccess>($control, $controlAccesses, $controlIndex) `,`
    custom<RegisterAccess>($lhs, $lhsAccesses, $lhsIndex) `,`
    custom<RegisterAccess>($rhs, $rhsAccesses, $rhsIndex)
    `` custom<AccessAttrs>(attr-dict, "{\"controlAccesses\", \"controlIndex\", \"lhsAccesses\", \"lhsIndex\", \"rhsAccesses\", \"rhsIndex\"}") `:`
    custom<RegisterTypes>(type($control), type($lhs), type($rhs), ref($control), ref($lhs), ref($rhs))
  }];
  let hasVerifier = 1;
  let arguments = (ins
    Arg<Variadic<QILLR_QRegType>, "", [MemReadAt<0, FullEffect>, MemWriteAt<1, FullEffect>]>:$control,
    Arg<Variadic<QILLR_QRegType>, "", [MemReadAt<0, FullEffect>, MemWriteAt<1, FullEffect>]>:$lhs,
    Arg<Variadic<QILLR_QRegType>, "", [MemReadAt<0, FullEffect>, MemWriteAt<1, FullEffect>]>:$rhs,
    OptionalProp<I64Prop>:$controlIndex,
    OptionalProp<I64Prop>:$lhsIndex,
    OptionalProp<I64Prop>:$rhsIndex,
    OptionalAttr<ArrayAttr>:$controlAccesses,
    OptionalAttr<ArrayAttr>:$lhsAccesses,
    OptionalAttr<ArrayAttr>:$rhsAccesses
  );
}

def QILLR_BarrierOp : Gate_Op<"barrier", [MemoryEffects<[MemRead, MemWrite]>]> {
  let summary = "Barrier operation";
  let description = [{ A barrier operation that prevents optimization across it. }];
  let builders = [OpBuilder<(ins
    "ValueRange":$input,
    CArg<"ArrayAttr", "nullptr">:$indices
  ), [{
    build($_builder, $_state, input, indices, nullptr);
  }]>];
  let assemblyFormat = [{
    custom<BarrierAccess>($input, $inputAccesses, $indices)
    `` custom<AccessAttrs>(attr-dict, "{\"inputAccesses\"}") `:`
    type($input)
  }];
  let hasVerifier = 1;
  let arguments = (ins
    Variadic<QILLR_QRegType>:$input,
    OptionalAttr<I64ArrayAttr>:$indices,
    OptionalAttr<ArrayAttr>:$inputAccesses
  );
}

def QILLR_CtrlOp : Gate_Op<"ctrl", [
  SingleBlock, AttrSizedOperandSegments, RecursiveMemoryEffects,
  MemoryEffects<[MemRead, MemWrite]>
]> {
  let summary = "Coherently controls a unitary region";
  let description = [{
    Applies the body's exact unitary when all controls are one, and identity
    otherwise. Controls and targets reference storage updated in place.
    Controls must select distinct qubits disjoint from the targets.
    targetSegments partitions the target operands into ordered selections bound
    to the body arguments. Access descriptors use the usual register selection
    rules. The body may capture classical values; qubits enter through its
    arguments. It ends with qillr.yield and must preserve target correspondence.
    Measurement, reset and storage lifetime changes are not unitary body actions.
  }];
  let arguments = (ins
    Variadic<QILLR_QRegType>:$controls,
    Variadic<QILLR_QRegType>:$targets,
    DenseI32ArrayAttr:$targetSegments,
    OptionalAttr<ArrayAttr>:$controlAccesses,
    OptionalAttr<ArrayAttr>:$targetAccesses
  );
  let regions = (region AnyRegion:$body);
  let assemblyFormat = [{
    ` ` `(` $controls `)` `targets` `(` $targets `)` attr-dict
    `:` functional-type(operands, results) $body
  }];
  let hasVerifier = 1;
  let hasRegionVerifier = 1;
}

def QILLR_YieldOp : QILLR_Op<"yield", [
  Pure, HasParent<"CtrlOp">, Terminator
]> {
  let summary = "Terminates a controlled region";
  let assemblyFormat = "attr-dict";
}

def QILLR_GateCallOp : Gate_Op<"call", [
  CallOpInterface,
  DeclareOpInterfaceMethods<SymbolUserOpInterface>]> {
  let assemblyFormat = [{
    $callee `(` custom<CallArguments>($operands, $argumentAccesses) `)`
    `` custom<AccessAttrs>(attr-dict, "{\"argumentAccesses\"}") `:` functional-type($operands, results)
  }];
  let summary = "Calls a gate with logical register arguments";
  let description = [{
    Each quantum formal denotes a logical register. A call binds its elements,
    in order, to the selected locations of the corresponding backing register
    operand. Accesses in the body are relative to the formal, including accesses
    passed to nested calls. Binding neither allocates nor copies storage.

    argumentAccesses, when present, has one entry per operand. An index integer
    selects one qubit, a range selects an inclusive progression, and unit selects
    the whole operand. Classical operands require unit entries. The selected
    extent must match the formal extent; calls do not implicitly broadcast.
    The assembly type lists describe the backing operands, not the formal types.
  }];

  let arguments = (ins
    FlatSymbolRefAttr:$callee,
    Variadic<AnyType>:$operands,
    OptionalAttr<DictArrayAttr>:$arg_attrs,
    OptionalAttr<DictArrayAttr>:$res_attrs,
    OptionalAttr<ArrayAttr>:$argumentAccesses
  );

  let builders = [
    OpBuilder<(ins "GateOp":$callee, CArg<"ValueRange", "{}">:$operands), [{
      $_state.addOperands(operands);
      $_state.addAttribute("callee", SymbolRefAttr::get(callee));
      $_state.addTypes(callee.getFunctionType().getResults());
    }]>,
    OpBuilder<(ins "SymbolRefAttr":$callee, "TypeRange":$results,
      CArg<"ValueRange", "{}">:$operands), [{
      $_state.addOperands(operands);
      $_state.addAttribute("callee", callee);
      $_state.addTypes(results);
    }]>,
    OpBuilder<(ins "StringAttr":$callee, "TypeRange":$results,
      CArg<"ValueRange", "{}">:$operands), [{
      build($_builder, $_state, SymbolRefAttr::get(callee), results, operands);
    }]>,
    OpBuilder<(ins "StringRef":$callee, "TypeRange":$results,
      CArg<"ValueRange", "{}">:$operands), [{
      build($_builder, $_state, StringAttr::get($_builder.getContext(), callee),
            results, operands);
    }]>
  ];

  let extraClassDeclaration = [{
    FunctionType getCalleeType();

    /// Get the argument operands to the called function.
    operand_range getArgOperands() {
      return {arg_operand_begin(), arg_operand_end()};
    }

    MutableOperandRange getArgOperandsMutable() {
      return getOperandsMutable();
    }

    operand_iterator arg_operand_begin() { return operand_begin(); }
    operand_iterator arg_operand_end() { return operand_end(); }

    /// Return the callee of this operation.
    CallInterfaceCallable getCallableForCallee() {
      return (*this)->getAttrOfType<SymbolRefAttr>("callee");
    }

    /// Set the callee for this operation.
    void setCalleeFromCallable(CallInterfaceCallable callee) {
      (*this)->setAttr("callee", cast<SymbolRefAttr>(callee));
    }
  }];
}

def QILLR_GateOp : Gate_Op<"gate", [
  IsolatedFromAbove,
  FunctionOpInterface
]> {
  let hasCustomAssemblyFormat = 1;
  let hasVerifier = 1;
  let summary = "Custom gate operation";
  let description = [{ A custom gate operation. }];
  let arguments = (ins
    SymbolNameAttr:$sym_name,
    OptionalAttr<DictArrayAttr>:$arg_attrs,
    OptionalAttr<DictArrayAttr>:$res_attrs,
    TypeAttrOf<FunctionType>:$function_type
  );

  let regions = (region AnyRegion:$body);

  let builders = [OpBuilder<(ins
    "StringRef":$name, "FunctionType":$type,
    CArg<"ArrayRef<NamedAttribute>", "{}">:$attrs,
    CArg<"ArrayRef<DictionaryAttr>", "{}">:$argAttrs)
  >];

  let extraClassDeclaration = [{
    static GateOp create(Location location, StringRef name, FunctionType type,
                         ArrayRef<NamedAttribute> attrs = {});

    //===------------------------------------------------------------------===//
    // FunctionOpInterface Methods
    //===------------------------------------------------------------------===//

    /// Returns the region on the current operation that is callable.
    ::mlir::Region *getCallableRegion() { return &getBody(); }

    /// Returns the argument types of this function.
    ArrayRef<Type> getArgumentTypes() { return getFunctionType().getInputs(); }

    /// Returns the result types of this function.
    ArrayRef<Type> getResultTypes() { return getFunctionType().getResults(); }

    //===------------------------------------------------------------------===//
    // SymbolOpInterface Methods
    //===------------------------------------------------------------------===//

    bool isDeclaration() { return false; }

    bool canDiscardOnUseEmpty() { return true; }
  }];
}

def QILLR_ReturnOp : QILLR_Op<"return", [
  Pure,
  HasParent<"GateOp">,
  ReturnLike,
  Terminator]> {
  let assemblyFormat = "attr-dict";
  let summary = "QILLR gate return operation";
  let description = [{
    The `QILLR.return` operation represents a return operation within a gate body.
    The operation takes no operands and produces no results.
    ```
  }];
}

//===----------------------------------------------------------------------===//
// Measurement related gate operations.
//===----------------------------------------------------------------------===//
def QILLR_MeasureOp : QILLR_Op<"measure", [MemoryEffects<[MemRead, MemWrite]>, AttrSizedOperandSegments]> {
    let summary = "Measure matching ordered quantum and result selections.";
    let description = [{ }];

    let builders = [OpBuilder<(ins
    "ValueRange":$input,
    "ValueRange":$result,
    CArg<"std::optional<int64_t>", "std::nullopt">:$inputIndex,
    CArg<"std::optional<int64_t>", "std::nullopt">:$resultIndex
  ), [{
    build($_builder, $_state, input, result, inputIndex, resultIndex, nullptr, nullptr);
  }]>];
  let assemblyFormat = [{
    custom<RegisterAccess>($input, $inputAccesses, $inputIndex) `,`
    custom<RegisterAccess>($result, $resultAccesses, $resultIndex)
    `` custom<AccessAttrs>(attr-dict, "{\"inputAccesses\", \"inputIndex\", \"resultAccesses\", \"resultIndex\"}") `:`
    custom<RegisterTypes>(type($input), type($result), ref($input), ref($result))
  }];
  let hasVerifier = 1;
  let arguments = (ins
      Variadic<QILLR_QRegType>:$input,
      Variadic<QILLR_RRegType>:$result,
      OptionalProp<I64Prop>:$inputIndex,
      OptionalProp<I64Prop>:$resultIndex,
    OptionalAttr<ArrayAttr>:$inputAccesses,
    OptionalAttr<ArrayAttr>:$resultAccesses
    );
}

def QILLR_ResetOp : QILLR_Op<"reset", [MemoryEffects<[MemRead, MemWrite]>]> {
  let summary = "Resets the qubit in the computational basis.";
  let description = [{ }];

  let builders = [OpBuilder<(ins
    "ValueRange":$input,
    CArg<"std::optional<int64_t>", "std::nullopt">:$index
  ), [{
    build($_builder, $_state, input, index, nullptr);
  }]>];
  let assemblyFormat = [{
    custom<RegisterAccess>($input, $inputAccesses, $index)
    `` custom<AccessAttrs>(attr-dict, "{\"inputAccesses\", \"index\"}") `:`
    type($input)
  }];
  let hasVerifier = 1;
  let arguments = (ins
    Arg<Variadic<QILLR_QRegType>, "", [MemReadAt<0, FullEffect>, MemWriteAt<1, FullEffect>]>:$input,
    OptionalProp<I64Prop>:$index,
    OptionalAttr<ArrayAttr>:$inputAccesses
  );
}

def QILLR_DeallocateOp : QILLR_Op<"deallocate", [MemoryEffects<[MemFree]>]> {
  let builders = [OpBuilder<(ins
    "ValueRange":$input,
    CArg<"std::optional<int64_t>", "std::nullopt">:$index
  ), [{ build($_builder, $_state, input, index, nullptr); }]>];
  let assemblyFormat = [{
    custom<RegisterAccess>($input, $inputAccesses, $index)
    `` custom<AccessAttrs>(attr-dict, "{\"inputAccesses\", \"index\"}") `:`
    type($input)
  }];
  let hasVerifier = 1;
  let summary = "Releases selected qubit storage.";
  let description = [{
    Releases each selected qubit location once. Whole-register, scalar, ranged
    and concatenated selections are supported. Released locations become invalid
    through every alias; unselected locations remain live. This does not reset
    qubits or release measurement result storage.
  }];

  let arguments = (ins
    Arg<Variadic<QILLR_QRegType>, "", [MemFree]>:$input,
    OptionalProp<I64Prop>:$index,
    OptionalAttr<ArrayAttr>:$inputAccesses
  );
}

#endif

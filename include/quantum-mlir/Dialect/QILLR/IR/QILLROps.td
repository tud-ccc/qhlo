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
    Selects start through inclusive stop with a nonzero stride, as in QASM.
    Endpoints must be in bounds and the stride must point toward stop. The
    positive extent is floor(abs(stop - start) / abs(stride)) + 1; stop need not
    be reached exactly. Source and result have the same register kind.
    Construction neither allocates nor transfers ownership of storage.
    Stop defaults to start and stride to one in custom assembly.
  }];
  let arguments = (ins QILLR_RegisterRef:$source,
      I64Attr:$start, I64Attr:$stop,
      DefaultValuedAttr<I64Attr, "1">:$stride);
  let results = (outs QILLR_RegisterRef:$result);
  let assemblyFormat = [{
    $source `[` $start `]` custom<SubviewRange>(ref($start), $stop, $stride)
    attr-dict `:` qualified(type($source)) `->` qualified(type($result))
  }];
  let extraClassDeclaration = [{
    /// Infer the positive extent, rejecting empty or overflowing ranges.
    ::llvm::FailureOr<int64_t> getStaticSize();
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
// Each quantum role is one sized SSA reference. Extent-one primitive operands
// broadcast; other operands must have equal extents and distinct lane locations.
class PrimitiveGate_Op<string mnemonic, list<Trait> traits = [MemoryEffects<[MemRead, MemWrite]>]>
    : Gate_Op<mnemonic, traits>{
  let assemblyFormat = [{
    $input
    attr-dict `:`
    qualified(type($input))
  }];
  let hasVerifier = 1;
  let arguments = (ins
    Arg<QILLR_QRegType, "", [MemReadAt<0, FullEffect>, MemWriteAt<1, FullEffect>]>:$input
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
    : Gate_Op<mnemonic, traits>{
  let assemblyFormat = [{
    $control `,`
    $target
    attr-dict `:`
    qualified(type($control)) `,` qualified(type($target))
  }];
  let hasVerifier = 1;
  let arguments = (ins
    Arg<QILLR_QRegType, "", [MemReadAt<0, FullEffect>, MemWriteAt<1, FullEffect>]>:$control,
    Arg<QILLR_QRegType, "", [MemReadAt<0, FullEffect>, MemWriteAt<1, FullEffect>]>:$target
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

def QILLR_SwapOp : Gate_Op<"swap", [MemoryEffects<[MemRead, MemWrite]>]> {
  let summary = "Swap gate operation";
  let description = [{
    The swap gate exchanges the quantum states of two qubits.
  }];
  let assemblyFormat = [{
    $lhs `,`
    $rhs
    attr-dict `:`
    qualified(type($lhs)) `,` qualified(type($rhs))
  }];
  let hasVerifier = 1;
  let arguments = (ins
    Arg<QILLR_QRegType, "", [MemReadAt<0, FullEffect>, MemWriteAt<1, FullEffect>]>:$lhs,
    Arg<QILLR_QRegType, "", [MemReadAt<0, FullEffect>, MemWriteAt<1, FullEffect>]>:$rhs
  );
}

//===----------------------------------------------------------------------===//
// Parametric single qubit gate operations.
//===----------------------------------------------------------------------===//
class RotationGate_Op<string mnemonic, list<Trait> traits = [MemoryEffects<[MemRead, MemWrite]>]>
    : Gate_Op<mnemonic, traits>{
  let assemblyFormat = [{
    `(` $angle `)` $input
    attr-dict `:`
    qualified(type($input))
  }];
  let hasVerifier = 1;
  let arguments = (ins
    Arg<QILLR_QRegType, "", [MemReadAt<0, FullEffect>, MemWriteAt<1, FullEffect>]>:$input,
    F64:$angle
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
  let assemblyFormat = [{
    `(` $theta `,` $phi `,` $lambda `)` $input
    attr-dict `:`
    qualified(type($input))
  }];
  let hasVerifier = 1;
  let arguments = (ins
    Arg<QILLR_QRegType, "", [MemReadAt<0, FullEffect>, MemWriteAt<1, FullEffect>]>:$input,
    F64:$theta,
    F64:$phi,
    F64:$lambda
  );
}

def QILLR_U2Op : Gate_Op<"U2", [MemoryEffects<[MemRead, MemWrite]>]> {
  let summary = "U2 gate operation";
  let description = [{ A single-qubit gate with two parameters φ and λ. Equivalent to U3(π/2, φ, λ). }];
  let assemblyFormat = [{
    `(` $phi `,` $lambda `)` $input
    attr-dict `:`
    qualified(type($input))
  }];
  let hasVerifier = 1;
  let arguments = (ins
    Arg<QILLR_QRegType, "", [MemReadAt<0, FullEffect>, MemWriteAt<1, FullEffect>]>:$input,
    F64:$phi,
    F64:$lambda
  );
}

def QILLR_U1Op : Gate_Op<"U1", [MemoryEffects<[MemRead, MemWrite]>]> {
  let summary = "U1 gate operation";
  let description = [{ A single-parameter unitary gate for phase rotation. Equivalent to Rz(λ). }];
  let assemblyFormat = [{
    `(` $lambda `)` $input
    attr-dict `:`
    qualified(type($input))
  }];
  let hasVerifier = 1;
  let arguments = (ins
    Arg<QILLR_QRegType, "", [MemReadAt<0, FullEffect>, MemWriteAt<1, FullEffect>]>:$input,
    F64:$lambda
  );
}

//===----------------------------------------------------------------------===//
// Controlled Parametric two qubit gate operations.
//===----------------------------------------------------------------------===//
class ControlledRotationGate_Op<string mnemonic, list<Trait> traits = [MemoryEffects<[MemRead, MemWrite]>]>
    : Gate_Op<mnemonic, traits>{
  let assemblyFormat = [{
    `(` $angle `)` $control `,`
    $target
    attr-dict `:`
    qualified(type($control)) `,` qualified(type($target))
  }];
  let hasVerifier = 1;
  let arguments = (ins
    Arg<QILLR_QRegType, "", [MemReadAt<0, FullEffect>, MemWriteAt<1, FullEffect>]>:$control,
    Arg<QILLR_QRegType, "", [MemReadAt<0, FullEffect>, MemWriteAt<1, FullEffect>]>:$target,
    F64:$angle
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
def QILLR_CCXOp : Gate_Op<"CCX", [MemoryEffects<[MemRead, MemWrite]>]> {
  let summary = "Toffoli (CCX) gate";
  let description = [{ Controlled-controlled-X gate. Flips target if both controls are |1>. }];
  let assemblyFormat = [{
    $control1 `,`
    $control2 `,`
    $target
    attr-dict `:`
    qualified(type($control1)) `,` qualified(type($control2)) `,` qualified(type($target))
  }];
  let hasVerifier = 1;
  let arguments = (ins
    Arg<QILLR_QRegType, "", [MemReadAt<0, FullEffect>, MemWriteAt<1, FullEffect>]>:$control1,
    Arg<QILLR_QRegType, "", [MemReadAt<0, FullEffect>, MemWriteAt<1, FullEffect>]>:$control2,
    Arg<QILLR_QRegType, "", [MemReadAt<0, FullEffect>, MemWriteAt<1, FullEffect>]>:$target
  );
}

def QILLR_CSwapOp : Gate_Op<"cswap", [MemoryEffects<[MemRead, MemWrite]>]> {
  let summary = "Controlled-swap gate operation";
  let description = [{
    The controlled-swap gate exchanges the quantum states of two qubits.
  }];
  let assemblyFormat = [{
    $control `,`
    $lhs `,`
    $rhs
    attr-dict `:`
    qualified(type($control)) `,` qualified(type($lhs)) `,` qualified(type($rhs))
  }];
  let hasVerifier = 1;
  let arguments = (ins
    Arg<QILLR_QRegType, "", [MemReadAt<0, FullEffect>, MemWriteAt<1, FullEffect>]>:$control,
    Arg<QILLR_QRegType, "", [MemReadAt<0, FullEffect>, MemWriteAt<1, FullEffect>]>:$lhs,
    Arg<QILLR_QRegType, "", [MemReadAt<0, FullEffect>, MemWriteAt<1, FullEffect>]>:$rhs
  );
}

def QILLR_BarrierOp : Gate_Op<"barrier", [MemoryEffects<[MemRead, MemWrite]>]> {
  let summary = "Barrier operation";
  let description = [{
    Prevents optimization across explicitly listed qubits. All operands must
    be supplied, including for a barrier covering all qubits. Repeated selections
    are allowed; an empty operand list is invalid.
  }];
  let assemblyFormat = [{
    $input
    attr-dict `:`
    qualified(type($input))
  }];
  let hasVerifier = 1;
  let arguments = (ins
    Variadic<QILLR_QRegType>:$input
  );
}

def QILLR_CtrlOp : Gate_Op<"ctrl", [
  SingleBlockImplicitTerminator<"YieldOp">,
  AttrSizedOperandSegments, RecursiveMemoryEffects,
  MemoryEffects<[MemRead, MemWrite]>
]> {
  let summary = "Coherently controls a unitary region";
  let description = [{
    Applies the body's exact unitary when all controls are one, and identity
    otherwise. Controls and targets reference storage updated in place.
    Controls must select distinct qubits disjoint from the targets.
    Each target is one logical reference matching its body argument's type.
    The body may capture classical values; qubits enter through its
    arguments. It ends with an implicit qillr.yield and must preserve target correspondence.
    Measurement, reset and storage lifetime changes are not unitary body actions.
  }];
  let arguments = (ins
    Variadic<QILLR_QRegType>:$controls,
    Variadic<QILLR_QRegType>:$targets
  );
  let regions = (region AnyRegion:$body);
  let assemblyFormat = [{
    ` ` `(` $controls `)` `targets` `(` $targets `)` attr-dict
    `:` functional-type(operands, results) $body
  }];
  let skipDefaultBuilders = 1;
  let builders = [OpBuilder<(ins "ValueRange":$controls, "ValueRange":$targets)>];
  let hasVerifier = 1;
  let hasRegionVerifier = 1;
}

def QILLR_BroadcastOp : Gate_Op<"broadcast", [
  SingleBlockImplicitTerminator<"YieldOp">, RecursiveMemoryEffects,
  MemoryEffects<[MemRead, MemWrite]>
]> {
  let summary = "Apply a gate region to affine-selected qubits in lane order";
  let description = [{
    Executes the body once for each lane i in ascending order. Inputs selected
    by the lane dimension must have equal extents and determine the lane count.
    If all selections are constant, the body executes once.
    The access_map has one dimension, no symbols, and one result per input.
    Result j selects the logical element of input j bound to body argument j.
    Initially each map result must be the lane dimension or a constant index;
    compose with subviews and concats for other reference layouts.

    Each body argument is a !qillr.qreg<1> reference to existing storage. The
    body applies ordinary gates or exactly typed calls and ends in an implicit qillr.yield.
    It may capture classical values; quantum references enter through block
    arguments. Construction neither allocates nor copies storage. Each lane
    observes updates from preceding lanes, including through repeated constant
    indices. No commutativity or simultaneous-execution promise is implied.

    Inputs may be views of the same allocation. Qubits used by one local gate
    application must be distinct; proving this through the affine mappings and
    aliases is a circuit-analysis responsibility, not this local verifier.
  }];
  let arguments = (ins Variadic<QILLR_QRegType>:$inputs,
    AffineMapAttr:$access_map);
  let regions = (region AnyRegion:$body);
  let assemblyFormat = [{
    ` ` `(` $inputs `)` `map` $access_map
    attr-dict `:` `(` qualified(type($inputs)) `)` $body
  }];
  let skipDefaultBuilders = 1;
  let builders = [OpBuilder<(ins "ValueRange":$inputs, "AffineMap":$accessMap)>];
  let extraClassDeclaration = [{
    /// The builder creates singleton reference arguments and an implicit yield.
    ::mlir::Block &getBodyBlock() { return getBody().front(); }
    /// Return the inferred lane count. Requires structurally valid IR.
    int64_t getNumLanes();
  }];
  let hasVerifier = 1;
  let hasRegionVerifier = 1;
}

def QILLR_YieldOp : QILLR_Op<"yield", [
  Pure, HasParent<"CtrlOp, BroadcastOp">, Terminator
]> {
  let summary = "Terminates a controlled or broadcast region";
  let assemblyFormat = "attr-dict";
}

def QILLR_GateCallOp : Gate_Op<"call", [
  CallOpInterface,
  DeclareOpInterfaceMethods<SymbolUserOpInterface>]> {
  let assemblyFormat = [{
    $callee `(` $operands `)`
    attr-dict `:` functional-type($operands, results)
  }];
  let summary = "Calls a gate with logical register arguments";
  let description = [{
    Each argument must exactly match its formal type. Quantum references bind
    storage in logical order without allocating or copying. Calls do not
    implicitly broadcast. Subviews and concatenations are ordinary arguments.
  }];

  let arguments = (ins
    FlatSymbolRefAttr:$callee,
    Variadic<AnyType>:$operands,
    OptionalAttr<DictArrayAttr>:$arg_attrs,
    OptionalAttr<DictArrayAttr>:$res_attrs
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
def QILLR_MeasureOp : QILLR_Op<"measure", [MemoryEffects<[MemRead, MemWrite]>]> {
    let summary = "Measure matching ordered quantum and result selections.";
    let description = [{ }];

    let assemblyFormat = [{
    $input `,`
    $result
    attr-dict `:`
    qualified(type($input)) `,` qualified(type($result))
  }];
  let hasVerifier = 1;
  let arguments = (ins
      QILLR_QRegType:$input,
      QILLR_RRegType:$result
  );
}

def QILLR_ResetOp : QILLR_Op<"reset", [MemoryEffects<[MemRead, MemWrite]>]> {
  let summary = "Resets the qubit in the computational basis.";
  let description = [{ }];

  let assemblyFormat = [{
    $input
    attr-dict `:`
    qualified(type($input))
  }];
  let hasVerifier = 1;
  let arguments = (ins
    Arg<QILLR_QRegType, "", [MemReadAt<0, FullEffect>, MemWriteAt<1, FullEffect>]>:$input
  );
}

def QILLR_DeallocOp : QILLR_Op<"dealloc", [MemoryEffects<[MemFree]>]> {
  let summary = "Release an entire owning quantum register allocation.";
  let description = [{
    The operand must reference an entire owned allocation, not a subview or
    concat. All aliases become invalid. Producers must uphold this lifetime
    contract; verification does not prove ownership.
  }];
  let arguments = (ins Arg<QILLR_QRegType, "", [MemFree]>:$input);
  let assemblyFormat = "$input attr-dict `:` qualified(type($input))";
}

#endif

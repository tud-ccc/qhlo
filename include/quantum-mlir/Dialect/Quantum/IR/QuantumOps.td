//===- Ops.td - Quantum dialect ops ----------------------*- tablegen -*-===//
//
// This is the definitions file for the Quantum dialect ops.
//
//===----------------------------------------------------------------------===//

#ifndef QUANTUM_OPS
#define QUANTUM_OPS

include "quantum-mlir/Dialect/Quantum/IR/QuantumTypes.td"
include "quantum-mlir/Dialect/QPU/IR/QPUTypes.td"
include "quantum-mlir/Dialect/Quantum/Interfaces/InferAffineSupportInterface.td"
include "quantum-mlir/Dialect/Quantum/Interfaces/InferRegisterMappingInterface.td"
include "quantum-mlir/Dialect/Quantum/Interfaces/InferPhasePolynomialInterface.td"
include "quantum-mlir/Dialect/Quantum/Interfaces/NativePhaseOpInterface.td"
include "mlir/Interfaces/CastInterfaces.td"
include "mlir/Interfaces/ControlFlowInterfaces.td"
include "mlir/IR/SymbolInterfaces.td"
include "mlir/Interfaces/CallInterfaces.td"
include "mlir/Interfaces/FunctionInterfaces.td"
include "mlir/Interfaces/InferTypeOpInterface.td"
include "mlir/Interfaces/SideEffectInterfaces.td"


//===----------------------------------------------------------------------===//
// Quantum OP templates
//===----------------------------------------------------------------------===//

class Gate_Op<string mnemonic, list<Trait> traits = []>
        : Quantum_Op<mnemonic, traits>;

class Memory_Op<string mnemonic, list<Trait> traits = []>
        : Quantum_Op<mnemonic, traits # [ConditionallySpeculatable]>
{
    code extraClassDeclaration = [{
        ::mlir::Speculation::Speculatability getSpeculatability() const {
            return ::mlir::Speculation::NotSpeculatable;
        }
    }];
}

class Observable_Op<string mnemonic, list<Trait> traits = []>
        : Quantum_Op<mnemonic, traits # [Pure]>;

class Measurement_Op<string mnemonic, list<Trait> traits = []>
        : Quantum_Op<mnemonic, traits>; 

//===----------------------------------------------------------------------===//
// Quantum dialect traits.
//===----------------------------------------------------------------------===//

// Inject no clone theorem verifier into operations
// that produce qubits
def NoClone : NativeOpTrait<"NoClone"> {
  let cppNamespace = "::mlir::quantum";
}

def Hermitian : NativeOpTrait<"Hermitian"> {
  let cppNamespace = "::mlir::quantum";
}

def Unitary : NativeOpTrait<"Unitary"> {
  let cppNamespace = "::mlir::quantum";
}

def Adjoint : NativeOpTrait<"Adjoint"> {
  let cppNamespace = "::mlir::quantum";
}

class AdjointTo<string op>
  : ParamNativeOpTrait<"AdjointTo", op> {
  let cppNamespace = "::mlir::quantum";
}


//===----------------------------------------------------------------------===//
// Quantum gate operations.
//===----------------------------------------------------------------------===//

// TODO: A gate is a unitary operation
def Quantum_GateOp : Quantum_Op<
  "gate",
  [
    IsolatedFromAbove,
    FunctionOpInterface,
    NoClone
  ]> {
  let hasCustomAssemblyFormat = 1;
  let summary = "A quantum gate operation";
  let description = [{ A quantum gate operation. }];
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

def Quantum_GateCallOp : Gate_Op<
  "call",
  [
    CallOpInterface,
    DeclareOpInterfaceMethods<SymbolUserOpInterface>,
    NoClone
  ]> {
  let assemblyFormat = [{ $callee `(` $operands `)` attr-dict `:` functional-type($operands, results) }];
  let summary = "Gate call operation";
  let description = [{ Gate call operation. }];

  let arguments = (ins
    FlatSymbolRefAttr:$callee,
    Variadic<AnyType>:$operands,
    OptionalAttr<DictArrayAttr>:$arg_attrs,
    OptionalAttr<DictArrayAttr>:$res_attrs
  );

  let results = (outs Variadic<AnyType>);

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

def Quantum_ReturnOp : Quantum_Op<
  "return",
  [
    Pure,
    HasParent<"GateOp">,
    ReturnLike,
    Terminator,
    NoClone
  ]> {
  let assemblyFormat = [{ attr-dict ($operands^ `:` qualified(type($operands)))? }];
  let summary = "Quantum gate return operation";
  let description = [{
    The `quantum.return` operation represents a return operation within a
    gate body.
    The operation takes variable number of operands and produces no results.
    The operand number and types must match the signature of the gate's
    function type that contains the operation.
    ```
  }];

  let arguments = (ins Variadic<AnyType>:$operands);

  let builders = [OpBuilder<(ins), [{
    build($_builder, $_state, ::mlir::ValueRange{});
  }]>];

  let hasVerifier = 1;
}

//===----------------------------------------------------------------------===//
// Quantum memory operations.
//===----------------------------------------------------------------------===//

def Quantum_AllocOp : Memory_Op<
  "alloc",
  [
    DeclareOpInterfaceMethods<InferAffineSupportInterface, ["getFreshQuantumResultIndices"]>,
    MemoryEffects<[
      MemRead
    ]>,
    DeclareOpInterfaceMethods<
      InferRegisterMappingInterface, ["inferResultMappings"]
    >,
    NoClone
  ]> {
  let assemblyFormat = [{ attr-dict `:` qualified(type($result)) }];
  let summary = "Allocate n qubits into a quantum register.";
  let description = [{
    Allocates a fixed number of N qubits into a single quantum register.
    Each qubit is initialized in the computational basis state |0>.

    Example:

    ```mlir
    %q0 = quantum.alloc : !quantum.qubit<5>
    ```
  }];

  let results = (outs Quantum_QubitType:$result);
}

def Quantum_DeallocOp : Memory_Op<
  "dealloc",
  [
    DeclareOpInterfaceMethods<InferAffineSupportInterface>,
    MemoryEffects<[
      MemRead,
      MemWrite
    ]>,
    DeclareOpInterfaceMethods<
      InferRegisterMappingInterface, ["inferResultMappings"]
    >,
    NoClone
  ]> {
    let assemblyFormat = [{ $input attr-dict `:` qualified(type($input)) }];
  let summary = "Release complete quantum register allocations.";
  let description = [{
    The operand must cover complete original allocations, merged if necessary.
    Releasing fragments or accessing released qubits is invalid. Producers must
    uphold this lifetime contract; verification does not prove ownership.
  }];

    let arguments = (ins
      Quantum_QubitType:$input
    );
}

def Quantum_ResetOp : Memory_Op<
  "reset",
  [
    MemoryEffects<[
      MemRead,
      MemWrite
    ]>,
    InferRegisterMappingInterface,
    InferPhasePolynomialInterface,
    NoClone
  ]> {
    let assemblyFormat = [{ $input attr-dict `:` qualified(type($input)) `->` qualified(type($result)) }];
  let summary = "Reset a quantum register.";
    let description = [{
    Reset qubits.

    Example:
    
    ```mlir
    %q0 = quantum.alloc : !quantum.qubit<5> 
    %quantum.reset (%q0) : !quantum.qubit<5> -> (!quantum.qubit<5>)
    ```
    }];

    let arguments = (ins
      Quantum_QubitType:$input
    );
    
    let results = (outs
      Quantum_QubitType:$result
    );
}

def Quantum_SplitOp : Memory_Op<
  "split",
  [
    DeclareOpInterfaceMethods<InferAffineSupportInterface>,
    MemoryEffects<[
      MemRead,
      MemWrite
    ]>,
    DeclareOpInterfaceMethods<
      InferRegisterMappingInterface, ["inferResultMappings"]
    >,
    DeclareOpInterfaceMethods<
      InferPhasePolynomialInterface, ["inferResultPolynomial"]
    >,
    NoClone
  ]> {
    let assemblyFormat = [{ $input attr-dict `:` functional-type(operands, results) }];
  let summary = "Split a qubit register into two sub-registers.";
    let description = [{
    Example: 

    ```mlir
    %q = quantum.alloc : !quantum.qubit<5>
    %q0, %q1 = quantum.split (%q) : (!quantum.qubit<5>) -> (!quantum.qubit<2>, !quantum.qubit<3>)
    ```
    }];

    let arguments = (ins Quantum_QubitType:$input);
    let results = (outs
      Variadic<Quantum_QubitType>:$result
    );
    let hasVerifier = 1;
}

def Quantum_MergeOp : Memory_Op<
  "merge",
  [
    DeclareOpInterfaceMethods<InferAffineSupportInterface>,
    MemoryEffects<[
      MemRead,
      MemWrite
    ]>,
    DeclareOpInterfaceMethods<
      InferRegisterMappingInterface, ["inferResultMappings"]
    >,
    NoClone
  ]> {
    let assemblyFormat = [{ $input attr-dict `:` functional-type(operands, results) }];
  let summary = "Combine qubit registers into a single one.";
    let description = [{
    Example:

    ```mlir
    %lhs = "quantum.alloc" () : () -> !quantum.qubit<3>
    %rhs = "quantum.alloc" () : () -> !quantum.qubit<2>
    %q = "quantum.merge" (%lhs, %rhs) : (!quantum.qubit<3>, !quantum.qubit<2>) -> (!quantum.qubit<5>)
    ```
    }];

    let arguments = (ins
        Variadic<Quantum_QubitType>:$input
    );

    let results = (outs Quantum_QubitType:$result);

    let hasVerifier = 1;
}

//===----------------------------------------------------------------------===//
// Quantum gate operations.
//===----------------------------------------------------------------------===//

class PrimitiveGate_Op<string mnemonic, list<Trait> traits = []> :
        Gate_Op<mnemonic, traits # [NoClone]>;

//===----------------------------------------------------------------------===//
// Single qubit gate operations.
//===----------------------------------------------------------------------===//

def Quantum_IdOp : PrimitiveGate_Op<
  "id",
  [
    Hermitian,
    NoMemoryEffect,
    AllTypesMatch<["input", "result"]>,
    InferRegisterMappingInterface,
    InferPhasePolynomialInterface
  ]> {
  let assemblyFormat = [{ $input attr-dict `:` qualified(type($input)) }];
  let summary = "Identity gate operation";
  let description = [{
    Example:
    %q1 = "quantum.id" (%q0): !quantum.qubit<1> -> !quantum.qubit<1>
  }];

  let arguments = (ins Quantum_QubitType:$input);
  let results = (outs Quantum_QubitType:$result);         
}

def Quantum_HOp : PrimitiveGate_Op<
  "H",
  [
    DeclareOpInterfaceMethods<InferAffineSupportInterface, ["getFreshQuantumResultIndices"]>,
    Hermitian,
    NoMemoryEffect,
    AllTypesMatch<["input", "result"]>,
    InferRegisterMappingInterface,
    DeclareOpInterfaceMethods<
      InferPhasePolynomialInterface, ["inferResultPolynomial"]
    >
  ]> {
  let assemblyFormat = [{ $input attr-dict `:` qualified(type($input)) }];
  let summary = "Hadamard gate operation";
  let description = [{
    Example:
    %q1 = "quantum.H" (%q0): !quantum.qubit<1> -> !quantum.qubit<1>
  }];

  let arguments = (ins Quantum_QubitType:$input);
  let results = (outs Quantum_QubitType:$result);
}

def Quantum_XOp : PrimitiveGate_Op<
  "X",
  [
    DeclareOpInterfaceMethods<InferAffineSupportInterface>,
    Hermitian,
    NoMemoryEffect,
    AllTypesMatch<["input", "result"]>,
    InferRegisterMappingInterface,
    InferPhasePolynomialInterface
  ]>{
  let assemblyFormat = [{ $input attr-dict `:` qualified(type($input)) }];
  let summary = "X gate operation (NOT gate)";
  let description = [{%out = "quantum.X"(%qubit) : !quantum.qubit<1> -> !quantum.qubit<1>}]; 
  let arguments = (ins Quantum_QubitType:$input);
  let results = (outs Quantum_QubitType:$result);
}

def Quantum_YOp : PrimitiveGate_Op<
  "Y",
  [
    Hermitian,
    NoMemoryEffect,
    AllTypesMatch<["input", "result"]>,
    InferRegisterMappingInterface
  ]> {
  let assemblyFormat = [{ $input attr-dict `:` qualified(type($input)) }];
  let summary = "Y gate operation (Pauli-Y gate)";
  let description = [{%out = "quantum.Y"(%qubit) : !quantum.qubit<1> -> !quantum.qubit<1>}];
  let arguments = (ins Quantum_QubitType:$input);
  let results = (outs Quantum_QubitType:$result);
}

def Quantum_ZOp : PrimitiveGate_Op<
  "Z",
  [
    Hermitian,
    NoMemoryEffect,
    AllTypesMatch<["input", "result"]>,
    InferRegisterMappingInterface
  ]> {
  let assemblyFormat = [{ $input attr-dict `:` qualified(type($input)) }];
  let summary = "Z gate operation (Pauli-Z gate)";
  let description = [{%out = "quantum.Z"(%qubit) : !quantum.qubit<1> -> !quantum.qubit<1>}];
  let arguments = (ins Quantum_QubitType:$input);
  let results = (outs Quantum_QubitType:$result);
}

def Quantum_SOp : PrimitiveGate_Op<
  "S",
  [
    DeclareOpInterfaceMethods<InferAffineSupportInterface>,
    DeclareOpInterfaceMethods<NativePhaseOpInterface>,
    Unitary,
    AdjointTo<"SdgOp">,
    NoMemoryEffect,
    AllTypesMatch<["input", "result"]>,
    InferRegisterMappingInterface
  ]> {
  let assemblyFormat = [{ $input attr-dict `:` qualified(type($input)) }];
  let summary = "S (phase) gate";
  let description = [{
    Example:
    %q1 = "quantum.S"(%q0): !quantum.qubit<1> -> !quantum.qubit<1>
  }];
  let arguments = (ins Quantum_QubitType:$input);
  let results = (outs Quantum_QubitType:$result);
}

def Quantum_SXOp : PrimitiveGate_Op<
  "SX",
  [
    Unitary,
    NoMemoryEffect,
    AllTypesMatch<["input", "result"]>,
    InferRegisterMappingInterface
  ]> {
  let assemblyFormat = [{ $input attr-dict `:` qualified(type($input)) }];
  let summary = "SX (phase) gate";
  let description = [{
    Example:
    %q1 = "quantum.SX"(%q0): !quantum.qubit<1> -> !quantum.qubit<1>
  }];
  let arguments = (ins Quantum_QubitType:$input);
  let results = (outs Quantum_QubitType:$result);
  let hasCanonicalizeMethod = 1;
}

def Quantum_TOp : PrimitiveGate_Op<
  "T",
  [
    DeclareOpInterfaceMethods<InferAffineSupportInterface>,
    DeclareOpInterfaceMethods<NativePhaseOpInterface>,
    Unitary,
    AdjointTo<"TdgOp">,
    NoMemoryEffect,
    AllTypesMatch<["input", "result"]>,
    InferRegisterMappingInterface
  ]> {
  let assemblyFormat = [{ $input attr-dict `:` qualified(type($input)) }];
  let summary = "T (pi/8) gate";
  let description = [{
    Example:
    %q1 = "quantum.T"(%q0): !quantum.qubit<1> -> !quantum.qubit<1>
  }];
  let arguments = (ins Quantum_QubitType:$input);
  let results = (outs Quantum_QubitType:$result);
}

def Quantum_SdgOp : PrimitiveGate_Op<
  "Sdg",
  [
    DeclareOpInterfaceMethods<InferAffineSupportInterface>,
    DeclareOpInterfaceMethods<NativePhaseOpInterface>,
    Unitary,
    AdjointTo<"SOp">,
    NoMemoryEffect,
    AllTypesMatch<["input", "result"]>,
    InferRegisterMappingInterface
  ]> {
  let assemblyFormat = [{ $input attr-dict `:` qualified(type($input)) }];
  let summary = "S-dagger gate";
  let description = [{
    Example:
    %q1 = "quantum.Sdg"(%q0): !quantum.qubit<1> -> !quantum.qubit<1>
  }];
  let arguments = (ins Quantum_QubitType:$input);
  let results = (outs Quantum_QubitType:$result);
}

def Quantum_TdgOp : PrimitiveGate_Op<
  "Tdg",
  [
    DeclareOpInterfaceMethods<InferAffineSupportInterface>,
    DeclareOpInterfaceMethods<NativePhaseOpInterface>,
    Unitary,
    AdjointTo<"TOp">,
    NoMemoryEffect,
    AllTypesMatch<["input", "result"]>,
    InferRegisterMappingInterface
  ]> {
  let assemblyFormat = [{ $input attr-dict `:` qualified(type($input)) }];
  let summary = "T-dagger gate";
  let description = [{
    Example:
    %q1 = "quantum.Tdg"(%q0): !quantum.qubit<1> -> !quantum.qubit<1>
  }];
  let arguments = (ins Quantum_QubitType:$input);
  let results = (outs Quantum_QubitType:$result);
}

//===----------------------------------------------------------------------===//
// Two qubit gate operations.
//===----------------------------------------------------------------------===//
def Quantum_CNOTOp : PrimitiveGate_Op<
  "CNOT",
  [
    DeclareOpInterfaceMethods<InferAffineSupportInterface>,
    Hermitian,
    NoMemoryEffect,
    AllTypesMatch<["input", "target", "control_out", "target_out"]>,
    InferRegisterMappingInterface,
    DeclareOpInterfaceMethods<
      InferPhasePolynomialInterface, ["inferResultPolynomial"]
    >
  ]> {
  let assemblyFormat = [{ $input `,` $target attr-dict `:` qualified(type($input)) }];
  let summary = "CNOT gate operation";
  let description = [{
    Example:
    ```mlir
    %qa1, %qb1 = "quantum.CNOT" (%qa0, %qb0) : (!quantum.qubit<1>, !quantum.qubit<1>) -> !quantum.qubit<1>, !quantum.qubit<1>
    ```
  }];

  let arguments = (ins
    Quantum_QubitType:$input,
    Quantum_QubitType:$target
  );
  let results = (outs
    Quantum_QubitType:$control_out,
    Quantum_QubitType:$target_out
  );
}

def Quantum_CZOp : PrimitiveGate_Op<
  "CZ",
  [
    Hermitian,
    NoMemoryEffect,
    AllTypesMatch<["control", "target", "control_out", "target_out"]>,
    InferRegisterMappingInterface
  ]> {
  let assemblyFormat = [{ $control `,` $target attr-dict `:` qualified(type($control)) }];
  let summary = "Controlled-Z gate";
  let description = [{
    Example:
    %q1, %q2 = "quantum.CZ"(%q0, %q1): (!quantum.qubit<1>, !quantum.qubit<1>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
  }];
  let arguments = (ins Quantum_QubitType:$control, Quantum_QubitType:$target);
  let results = (outs Quantum_QubitType:$control_out, Quantum_QubitType:$target_out);
}

def Quantum_SWAPOp : PrimitiveGate_Op<
  "SWAP",
  [
    DeclareOpInterfaceMethods<InferAffineSupportInterface>,
    Hermitian,
    NoMemoryEffect,
    AllTypesMatch<[ "lhs", "rhs","result_lhs", "result_rhs"]>,
    InferRegisterMappingInterface,
    DeclareOpInterfaceMethods<
      InferPhasePolynomialInterface, ["inferResultPolynomial"]
    >
  ]> {
  let assemblyFormat = [{ $lhs `,` $rhs attr-dict `:` qualified(type($lhs)) }];
  let summary = "SWAP gate";
  let description = [{
    Swaps the states of two qubits.
  }];
  let arguments = (ins
    Quantum_QubitType:$lhs,
    Quantum_QubitType:$rhs
  );
  let results = (outs
    Quantum_QubitType:$result_lhs,
    Quantum_QubitType:$result_rhs
  );
}

//===----------------------------------------------------------------------===//
// Parametric single qubit gate operations.
//===----------------------------------------------------------------------===//
def Quantum_RxOp : PrimitiveGate_Op<
  "Rx",
  [
    Unitary,
    NoMemoryEffect,
    AllTypesMatch<["input", "result"]>,
    InferRegisterMappingInterface
  ]> {
  let assemblyFormat = [{ `(` $theta `)` $input attr-dict `:` qualified(type($input)) }];
  let summary = "x rotation gate operation";
  let description = [{
    Example:
    %theta = arith.constant 0.34 : f64
    %q1 = "quantum.Rx" (%q0, %theta): !quantum.qubit<1>, f64 -> !quantum.qubit<1>
  }];

  let arguments = (ins
    Quantum_QubitType:$input,
    F64:$theta
  );
  let results = (outs Quantum_QubitType:$result);
  let hasCanonicalizeMethod = 1;
}

def Quantum_RyOp : PrimitiveGate_Op<
  "Ry",
  [
    Unitary,
    NoMemoryEffect,
    AllTypesMatch<["input", "result"]>,
    InferRegisterMappingInterface
  ]> {
  let assemblyFormat = [{ `(` $theta `)` $input attr-dict `:` qualified(type($input)) }];
  let summary = "y rotation gate operation";
  let description = [{
    Example:
    %theta = arith.constant 0.34 : f64
    %q1 = "quantum.Ry" (%q0, %theta): !quantum.qubit<1>, f64 -> !quantum.qubit<1>
  }];

  let arguments = (ins
    Quantum_QubitType:$input,
    F64:$theta
  );
  let results = (outs Quantum_QubitType:$result);
  let hasCanonicalizeMethod = 1;
}

def Quantum_RzOp : PrimitiveGate_Op<
  "Rz",
  [
    DeclareOpInterfaceMethods<InferAffineSupportInterface>,
    Unitary,
    NoMemoryEffect,
    AllTypesMatch<["input", "result"]>,
    InferRegisterMappingInterface,
    InferPhasePolynomialInterface
  ]> {
  let assemblyFormat = [{ `(` $theta `)` $input attr-dict `:` qualified(type($input)) }];
  let summary = "z rotation gate operation";
  let description = [{
    Example:
    %theta = arith.constant 0.34 : f64
    %q1 = "quantum.Rz" (%q0, %theta): !quantum.qubit<1>, f64 -> !quantum.qubit<1>
  }];

  let arguments = (ins
    Quantum_QubitType:$input,
    F64:$theta
  );
  let results = (outs Quantum_QubitType:$result);
  let hasCanonicalizeMethod = 1;
}

def Quantum_PhaseOp : PrimitiveGate_Op<
  "P",
  [
    Unitary,
    NoMemoryEffect,
    AllTypesMatch<["input", "result"]>,
    InferRegisterMappingInterface
  ]> {
  let assemblyFormat = [{ `(` $theta `)` $input attr-dict `:` qualified(type($input)) }];
  let summary = "Phase gate";
  let description = [{
    Example:
    %q1 = "quantum.P"(%q0, %theta): !quantum.qubit<1> -> !quantum.qubit<1>
  }];
  let arguments = (ins
    Quantum_QubitType:$input,
    F64:$theta
  );
  let results = (outs Quantum_QubitType:$result);
}

def Quantum_U3Op : PrimitiveGate_Op<
  "U3",
  [
    Unitary,
    NoMemoryEffect,
    AllTypesMatch<["input", "result"]>,
    InferRegisterMappingInterface
  ]> {
  let assemblyFormat = [{ `(` $theta `,` $phi `,` $lambda `)` $input attr-dict `:` qualified(type($input)) }];
  let summary = "U3 universal single-qubit gate operation";
  let description = [{
    Example:
    %q1 = "quantum.U3"(%q0, %theta, %phi, %lambda) : (!quantum.qubit<1>, f64, f64, f64) -> !quantum.qubit<1>
  }];
  let arguments = (ins Quantum_QubitType:$input, F64:$theta, F64:$phi, F64:$lambda);
  let results = (outs Quantum_QubitType:$result);
}

def Quantum_U2Op : PrimitiveGate_Op<
  "U2",
  [
    Unitary,
    NoMemoryEffect,
    AllTypesMatch<["input", "result"]>,
    InferRegisterMappingInterface
  ]> {
  let assemblyFormat = [{ `(` $phi `,` $lambda `)` $input attr-dict `:` qualified(type($input)) }];
  let summary = "U2 single-qubit gate operation";
  let description = [{
    Example:
    %q1 = "quantum.U2"(%q0, %phi, %lambda) : (!quantum.qubit<1>, f64, f64) -> !quantum.qubit<1>
  }];
  let arguments = (ins Quantum_QubitType:$input, F64:$phi, F64:$lambda);
  let results = (outs Quantum_QubitType:$result);
}

def Quantum_U1Op : PrimitiveGate_Op<
  "U1",
  [
    Unitary,
    NoMemoryEffect,
    AllTypesMatch<["input", "result"]>,
    InferRegisterMappingInterface
  ]> {
  let assemblyFormat = [{ `(` $lambda `)` $input attr-dict `:` qualified(type($input)) }];
  let summary = "U1 phase gate operation";
  let description = [{
    Example:
    %q1 = "quantum.U1"(%q0, %lambda) : (!quantum.qubit<1>, f64) -> !quantum.qubit<1>
  }];
  let arguments = (ins Quantum_QubitType:$input, F64:$lambda);
  let results = (outs Quantum_QubitType:$result);
}

//===----------------------------------------------------------------------===//
// Controlled Parametric two qubit gate operations.
//===----------------------------------------------------------------------===//
def Quantum_CRzOp : PrimitiveGate_Op<
  "CRz",
  [
    Unitary,
    NoMemoryEffect,
    AllTypesMatch<["control", "target", "control_out", "target_out"]>,
    InferRegisterMappingInterface
  ]> {
  let assemblyFormat = [{ `(` $angle `)` $control `,` $target attr-dict `:` qualified(type($control)) }];
  let summary = "Controlled-Rz gate operation";
  let description = [{
    Example:
    %q1, %q2 = "quantum.CRz"(%q0, %q1, %angle) : (!quantum.qubit<1>, !quantum.qubit<1>, f64) -> (!quantum.qubit<1>, !quantum.qubit<1>)
  }];
  let arguments = (ins Quantum_QubitType:$control, Quantum_QubitType:$target, F64:$angle);
  let results = (outs Quantum_QubitType:$control_out, Quantum_QubitType:$target_out);
  let hasCanonicalizeMethod = 1;
}

def Quantum_CRyOp : PrimitiveGate_Op<
  "CRy",
  [
    Unitary,
    NoMemoryEffect,
    AllTypesMatch<["control", "target", "control_out", "target_out"]>,
    InferRegisterMappingInterface
  ]> {
  let assemblyFormat = [{ `(` $angle `)` $control `,` $target attr-dict `:` qualified(type($control)) }];
  let summary = "Controlled-Ry gate operation";
  let description = [{
    Example:
    %q1, %q2 = "quantum.CRy"(%q0, %q1, %angle) : (!quantum.qubit<1>, !quantum.qubit<1>, f64) -> (!quantum.qubit<1>, !quantum.qubit<1>)
  }];
  let arguments = (ins Quantum_QubitType:$control, Quantum_QubitType:$target, F64:$angle);
  let results = (outs Quantum_QubitType:$control_out, Quantum_QubitType:$target_out);
  let hasCanonicalizeMethod = 1;
}

def Quantum_CU1Op : PrimitiveGate_Op<
  "CU1",
  [
    Unitary,
    NoMemoryEffect,
    AllTypesMatch<["control", "target", "control_out", "target_out"]>,
    InferRegisterMappingInterface
  ]> {
  let assemblyFormat = [{ `(` $angle `)` $control `,` $target attr-dict `:` qualified(type($control)) }];
  let summary = "Controlled-U1 gate operation";
  let description = [{
    Example:
    %q1, %q2 = "quantum.CU1"(%q0, %q1, %angle) : (!quantum.qubit<1>, !quantum.qubit<1>, f64) -> (!quantum.qubit<1>, !quantum.qubit<1>)
  }];
  let arguments = (ins Quantum_QubitType:$control, Quantum_QubitType:$target, F64:$angle);
  let results = (outs Quantum_QubitType:$control_out, Quantum_QubitType:$target_out);
}

//===----------------------------------------------------------------------===//
// Multiqubit/Universal/Custom gate operations.
//===----------------------------------------------------------------------===//
def Quantum_CCXOp : PrimitiveGate_Op<
  "CCX",
  [
    Hermitian,
    NoMemoryEffect,
    AllTypesMatch<["control1", "control2", "target", "control1_out", "control2_out", "target_out"]>,
    InferRegisterMappingInterface
  ]> {
  let assemblyFormat = [{ $control1 `,` $control2 `,` $target attr-dict `:` qualified(type($control1)) }];
  let summary = "Toffoli (CCX) gate";
  let description = [{
    Example:
    %q1, %q2, %q3 = "quantum.CCX"(%q0, %q1, %q2): (!quantum.qubit<1>, !quantum.qubit<1>, !quantum.qubit<1>) -> (!quantum.qubit<1>, !quantum.qubit<1>, !quantum.qubit<1>)
  }];
  let arguments = (ins Quantum_QubitType:$control1, Quantum_QubitType:$control2, Quantum_QubitType:$target);
  let results = (outs Quantum_QubitType:$control1_out, Quantum_QubitType:$control2_out, Quantum_QubitType:$target_out);
}

def Quantum_CSWAPOp : PrimitiveGate_Op<
  "CSWAP",
  [
    Hermitian,
    NoMemoryEffect,
    AllTypesMatch<["control", "control_out", "lhs", "rhs", "lhs_out", "rhs_out"]>,
    InferRegisterMappingInterface
  ]> {
  let assemblyFormat = [{ $control `,` $lhs `,` $rhs attr-dict `:` qualified(type($control)) }];
  let summary = "Controlled-SWAP gate";
  let description = [{
    Controlled swap of the states of two qubits.
  }];
  let arguments = (ins
    Quantum_QubitType:$control,    
    Quantum_QubitType:$lhs,
    Quantum_QubitType:$rhs
  );
  let results = (outs
    Quantum_QubitType:$control_out,
    Quantum_QubitType:$lhs_out,
    Quantum_QubitType:$rhs_out
  );
}

def Quantum_BarrierOp : PrimitiveGate_Op<
  "barrier",
  [
    AllTypesMatch<["input", "result"]>,
    InferRegisterMappingInterface,
    DeclareOpInterfaceMethods<
      InferPhasePolynomialInterface, ["inferResultPolynomial"]
    >
  ]> {
  let assemblyFormat = [{ ` ` `(` $input `)` attr-dict `:` functional-type(operands, results) }];
  let summary = "Barrier operation";
  let description = [{
    Barrier operation acting as a synchronization point without modifying qubits.
  }];

  let arguments = (ins Variadic<Quantum_QubitType>:$input);
  let results = (outs Variadic<Quantum_QubitType>:$result);
}

//===----------------------------------------------------------------------===//
// Controlled region ops.
//===----------------------------------------------------------------------===//

def Quantum_CtrlOp : PrimitiveGate_Op<
  "ctrl",
  [
    Unitary,
    SingleBlock,
    AllTypesMatch<["input", "result"]>
  ]> {
  let assemblyFormat = [{ ` ` `(` $input `)` attr-dict `:` functional-type(operands, results) $body }];
  let summary = "Controlled unitary region";
  let description = [{
    The first `nctrls` input operands are single-qubit controls. The remaining
    operands are targets and are passed to the region as block arguments.
    `nctrls` defaults to one. Results have the same types and order as inputs:
    forwarded controls followed by the updated targets from `quantum.yield`.
    The region may capture classical values, but must access qubits through its
    block arguments. It must contain exactly one block ending in `quantum.yield`.
  }];

  let arguments = (ins
    Variadic<Quantum_QubitType>:$input,
    DefaultValuedAttr<IndexAttr, "1">:$nctrls
  );
  let results = (outs Variadic<Quantum_QubitType>:$result);
  let regions = (region AnyRegion:$body);
  let builders = [
    OpBuilder<(ins "ValueRange":$controls, "ValueRange":$targets)>
  ];
  let extraClassDeclaration = [{
    ::mlir::Block &getBodyBlock() {
      return getBody().front();
    }
  }];
  let hasVerifier = 1;
  let hasRegionVerifier = 1;
}

def Quantum_YieldOp : Quantum_Op<
  "yield",
  [
    Pure,
    HasParent<"CtrlOp">,
    ReturnLike,
    Terminator,
    NoClone
  ]> {
  let assemblyFormat = [{ attr-dict ($args^ `:` qualified(type($args)))? }];
  let summary = "Yield updated targets from a controlled region";
  let description = [{
    Terminates a `quantum.ctrl` body. Operands must match the target result
    types, excluding the leading control results. Controls are forwarded by
    the enclosing operation and must not be yielded by the body.
  }];
  let arguments = (ins Variadic<Quantum_QubitType>:$args);
  let hasVerifier = 1;
}

//===----------------------------------------------------------------------===//
// Measurement related gate operations.
//===----------------------------------------------------------------------===//

def Quantum_MeasureOp : Memory_Op<
  "measure",
  [
    MemoryEffects<[MemRead]>,
    AllTypesMatch<["input", "result"]>,
    DeclareOpInterfaceMethods<
      InferRegisterMappingInterface, ["inferResultMappings"]
    >,
    NoClone
  ]> {
    let assemblyFormat = [{ $input attr-dict `:` functional-type(operands, results) }];
  let summary = "Measure a qubit register of size N.";
  let hasVerifier = 1;
    let description = [{
      %q0 = quantum.alloc : !quantum.qubit<2>
      %m, %qm = quantum.measure %q0 : (!quantum.qubit<2>) -> (!qpu.measurement<2>, !quantum.qubit<2>)
    }];

    let arguments = (ins Quantum_QubitType:$input);
    let results = (outs
      QPU_MeasurementType:$measurement,
      Quantum_QubitType:$result
    );
}

#endif // QUANTUM_OPS

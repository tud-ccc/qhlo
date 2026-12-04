//===- Base.td - QILLR dialect base ------------------------*- tablegen -*-===//
//
// This is the definitions file for the QILLR dialect base.
//
//===----------------------------------------------------------------------===//

#ifndef QILLR_BASE
#define QILLR_BASE

include "mlir/IR/BuiltinAttributes.td"
include "mlir/IR/BuiltinTypes.td"
include "mlir/IR/OpBase.td"
include "mlir/IR/EnumAttr.td"
include "mlir/Interfaces/SideEffectInterfaces.td"

def QILLR_Dialect : Dialect {
    let name = "qillr";
    let cppNamespace = "::mlir::qillr";

    let summary = "In-place quantum operations on register references";
    let description = [{
        Register references denote ordered storage locations. Allocations own
        storage; selections and concatenations alias it without copying or
        transferring ownership. Aliased accesses observe the same contents.

        Register extents are fixed and positive. Indices must be in bounds;
        ranges use inclusive bounds and a nonzero stride. Operand groups
        concatenate selections in order. Current accesses use constant indices.

        Deallocation releases selected qubit locations. Accessing or releasing
        a freed location through any alias is invalid; other locations remain
        live. Dropping a reference does not release storage.
    }];

    let useDefaultTypePrinterParser = 1;
    let useDefaultAttributePrinterParser = 1;
    //let useFoldAPI = kEmitFoldAdaptorFolder;

    let dependentDialects = [
        "mlir::quantum::QuantumDialect",
        "mlir::tensor::TensorDialect",
        "mlir::scf::SCFDialect"
    ];

    code extraClassDeclaration = [{
    private:
        void registerOps();
        void registerTypes();
        void registerAttributes();
    }];
}

// Template for attributes.
// class QILLR_Attr<string name, list<Trait> traits = []>
//         : AttrDef<QILLR_Dialect, name, traits>;
// Template for ops.
class QILLR_Op<string mnemonic, list<Trait> traits = []>
        : Op<QILLR_Dialect, mnemonic, traits>;
        
// Template for types.
class QILLR_Type<string name, list<Trait> traits = []>
        : TypeDef<QILLR_Dialect, name, traits>;

class Gate_Op<string mnemonic, list<Trait> traits = []>
        : QILLR_Op<mnemonic, traits>;

class Memory_Op<string mnemonic, list<Trait> traits = []> :
        QILLR_Op<mnemonic, traits>;

#endif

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

        Register extents are fixed and positive. Consumers take sized SSA
        references; subviews and concats define selections and logical order.

        Deallocation releases an entire owned allocation and invalidates all
        aliases. Views do not own storage. Producers are responsible for valid
        lifetimes; ownership is a semantic contract, not a verifier analysis.
    }];

    let useDefaultTypePrinterParser = 1;
    let useDefaultAttributePrinterParser = 0;
    //let useFoldAPI = kEmitFoldAdaptorFolder;

    let dependentDialects = [
        "mlir::quantum::QuantumDialect",
        "mlir::qpu::QPUDialect",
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

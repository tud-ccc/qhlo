//===- StatePromotionInterfaces.td - State promotion contracts -*- tablegen -*-===//
#ifndef QUANTUM_MLIR_STATE_PROMOTION_INTERFACES
#define QUANTUM_MLIR_STATE_PROMOTION_INTERFACES

include "mlir/IR/OpBase.td"

def StateRootOpInterface : OpInterface<"StateRootOpInterface"> {
  let cppNamespace = "::mlir::state_promotion";
  let description = [{
    Describes an owned state root without materializing its contents. The root
    reference remains stable until all state accesses have been promoted and reference
    cleanup is complete. Initial-state construction belongs to the target policy.
  }];
  let methods = [
    InterfaceMethod<"Describe the owned root and its positive static extent.",
      "::mlir::state_promotion::StateRoot", "getStateRoot", (ins)>,
    InterfaceMethod<"Return an empty string if supported, otherwise a reason. No mutation.",
      "::llvm::StringRef", "getPromotionUnsupportedReason", (ins)>
  ];
}

def StateReferenceOpInterface : OpInterface<"StateReferenceOpInterface"> {
  let cppNamespace = "::mlir::state_promotion";
  let description = [{
    Resolves reference results to ordered root segments without reading state.
    Multi-source references are allowed. Unknown provenance and lack of a
    distinctness proof must remain explicit. Successfully resolved segments
    must be nonempty and in bounds, and their counts must sum to the positive
    static reference extent. Resolution must not mutate IR.
  }];
  let methods = [
    InterfaceMethod<"Resolve one reference result, reusing source dialect utilities.",
      "::llvm::FailureOr<::mlir::state_promotion::StateReference>",
      "resolveStateReference", (ins "::mlir::Value":$reference)>,
    InterfaceMethod<"Return an empty string if supported, otherwise a reason. No mutation.",
      "::llvm::StringRef", "getPromotionUnsupportedReason", (ins)>
  ];
}

def StateAccessOpInterface : OpInterface<"StateAccessOpInterface"> {
  let cppNamespace = "::mlir::state_promotion";
  let description = [{
    Describes logical state accesses in argument order, independently of current
    contents. The driver partitions roots and invokes the rewrite exactly once.
    Transitions jointly update disjoint logical operands, or the union of
    selected pieces when requested. A lifetime end consumes one whole root.
    Ordinary result replacements remain a later extension.
  }];
  let methods = [
    InterfaceMethod<"Describe accesses without mutation or current-state lookup.",
      "::llvm::SmallVector<::mlir::state_promotion::StateAccess>",
      "getStateAccesses", (ins)>,
    InterfaceMethod<[{Whether to preserve disjoint logical operands or forward
      the union of selected pieces once. No mutation.}],
      "::mlir::state_promotion::StateOverlapPolicy", "getStateOverlapPolicy",
      (ins), "", [{ return ::mlir::state_promotion::StateOverlapPolicy::Disjoint; }]>,
    InterfaceMethod<"Return an empty string if supported, otherwise a reason. No mutation.",
      "::llvm::StringRef", "getPromotionUnsupportedReason", (ins)>,
    InterfaceMethod<[{Emit the target operation without erasing the source operation.
      Return one successor per supplied state in the same order, or no states
      for a lifetime end. Disjoint policy supplies logical operands; Union policy
      supplies distinct partition pieces in first-encounter order. Called only
      after support checking; failure is not allowed.
      All edits must use the rewriter.}],
      "::llvm::SmallVector<::mlir::Value>", "rewriteWithStates",
      (ins "::mlir::ValueRange":$states,
           "::mlir::ValueRange":$remappedOperands,
           "::mlir::ConversionPatternRewriter &":$rewriter)>
  ];
}
#endif

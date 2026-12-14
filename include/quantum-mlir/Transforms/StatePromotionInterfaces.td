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
    Ordinary SSA results are replaced separately from successor state values.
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
      Return ordinary source-result replacements in source-result order.
      Return one successor per supplied state in the same order, or no states
      for a lifetime end. Disjoint policy supplies logical operands; Union policy
      supplies distinct partition pieces in first-encounter order. Called only
      after support checking; failure is not allowed.
      All edits must use the rewriter. Region-bearing operations use
      StateRegionOpInterface instead of this leaf emission callback.}],
      "::mlir::state_promotion::StateAccessRewrite", "rewriteWithStates",
      (ins "::mlir::ValueRange":$states,
           "::mlir::ValueRange":$remappedOperands,
           "::mlir::ConversionPatternRewriter &":$rewriter), "", [{
        llvm_unreachable("region promotion must use StateRegionOpInterface");
      }]>
  ];
}

def StateRegionOpInterface : OpInterface<"StateRegionOpInterface"> {
  let cppNamespace = "::mlir::state_promotion";
  let description = [{
    Describes straight-line region entry roots and coordinated state transfer.
    Setup moves the source body and binds borrowed source references to incoming
    target arguments. The driver converts non-terminator operations in order;
    finalization owns source terminator replacement using the latest borrowed
    states. After retiring region-local
    bindings, the driver invokes cleanup to remove temporary source identities
    and restore the target region's signature before the rewrite succeeds.
    This does not describe CFG or loop semantics. Operations accessing outer
    roots also implement StateAccessOpInterface; callable definitions have only
    this region interface.
  }];
  let methods = [
    InterfaceMethod<"Describe borrowed source entry roots without mutation.",
      "::llvm::SmallVector<::mlir::state_promotion::StateRoot>",
      "getEntryStateRoots", (ins)>,
    InterfaceMethod<"Return an empty string if supported, otherwise a reason. No mutation.",
      "::llvm::StringRef", "getPromotionUnsupportedReason", (ins)>,
    InterfaceMethod<"Move the body and establish target arguments and reference bindings.",
      "::mlir::state_promotion::StateRegionSetup", "setupStateRegion",
      (ins "::mlir::ValueRange":$states,
           "::mlir::ValueRange":$remappedOperands,
           "::mlir::ConversionPatternRewriter &":$rewriter)>,
    InterfaceMethod<[{Replace the source terminator with a target return/yield.
      Return the enclosing operation's successor states, including forwarded
      controls. Callable definitions return no enclosing SSA values.}],
      "::llvm::SmallVector<::mlir::Value>", "finalizeStateRegion",
      (ins "::mlir::Operation *":$converted,
           "::mlir::ValueRange":$outgoing,
           "::mlir::ConversionPatternRewriter &":$rewriter)>,
    InterfaceMethod<[{Erase remaining source identity producers and temporary
      arguments through rewriter APIs. Called after nested conversion and
      finalization, with region-local driver bindings already retired. Restore
      target argument/signature agreement and leave no source references in the
      converted region. The converted operation and its result values must
      remain unchanged. Supported construction must not fail.}],
      "void", "cleanupStateRegion",
      (ins "::mlir::Operation *":$converted,
           "::mlir::ConversionPatternRewriter &":$rewriter)>
  ];
}
#endif

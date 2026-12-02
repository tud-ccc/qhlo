//===- InferAffineSupportInterface.td - Affine support inference -*- tablegen -*-===//

#ifndef MLIR_QUANTUM_INTERFACES_INFERAFFINESUPPORTINTERFACE
#define MLIR_QUANTUM_INTERFACES_INFERAFFINESUPPORTINTERFACE

include "mlir/IR/OpBase.td"

def InferAffineSupportInterface : OpInterface<"InferAffineSupportInterface"> {
  let cppNamespace = "::mlir::quantum";
  let description = [{
    Infers all quantum result predicates over the supplied fixed environment.
    Tuple order follows quantum ports and register lanes. Fresh predicates are
    supplied by the caller; implementations neither allocate symbols nor publish
    analysis state. Basis support alone does not establish phase rewrite legality.
  }];
  let methods = [
    InterfaceMethod<[{Returns increasing indices into the complete result list.}],
      "::llvm::SmallVector<unsigned>", "getFreshQuantumResultIndices",
      (ins), "", [{ return {}; }]>,
    InterfaceMethod<[{Infers the complete result tuple from checked operand and
                       fresh-result tuples. Failure publishes no results.}],
      "::llvm::FailureOr<::llvm::SmallVector<::mlir::quantum::AffineSupportTuple>>",
      "inferAffineSupport",
      (ins "const ::mlir::quantum::gf2::SymbolEnvironment &":$environment,
           "::llvm::ArrayRef<::mlir::quantum::AffineSupportTuple>":$operands,
           "::llvm::ArrayRef<::mlir::quantum::AffineSupportTuple>":$freshResults)>
  ];
}

#endif // MLIR_QUANTUM_INTERFACES_INFERAFFINESUPPORTINTERFACE

//===- ExpandRegisterAccesses.cpp - Lower constant grouped accesses
//--------===//
//
//===----------------------------------------------------------------------===//

#include "mlir/IR/BuiltinOps.h"
#include "mlir/Pass/Pass.h"
#include "quantum-mlir/Dialect/QILLR/IR/QILLRAccess.h"
#include "quantum-mlir/Dialect/QILLR/Transforms/Passes.h"

namespace mlir::qillr {
#define GEN_PASS_DEF_EXPANDREGISTERACCESSES
#include "quantum-mlir/Dialect/QILLR/Transforms/Passes.h.inc"

namespace {
struct ExpandRegisterAccessesPass
        : impl::ExpandRegisterAccessesBase<ExpandRegisterAccessesPass> {
    void runOnOperation() override
    {
        if (failed(expandRegisterAccesses(getOperation()))) signalPassFailure();
    }
};
} // namespace

std::unique_ptr<Pass> createExpandRegisterAccessesPass()
{ return std::make_unique<ExpandRegisterAccessesPass>(); }
} // namespace mlir::qillr

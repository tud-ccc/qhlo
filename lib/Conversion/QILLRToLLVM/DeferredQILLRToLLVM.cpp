// Temporary boundary until the explicit-reference backend migration (prompt
// 10).
#include "mlir/Dialect/LLVMIR/LLVMDialect.h"
#include "mlir/Dialect/Tensor/IR/Tensor.h"
#include "quantum-mlir/Conversion/QILLRToLLVM/QILLRToLLVM.h"
#include "quantum-mlir/Dialect/QPU/IR/QPUOps.h"

namespace mlir {
#define GEN_PASS_DEF_CONVERTQILLRTOLLVM
#include "quantum-mlir/Conversion/Passes.h.inc"

namespace {
struct DeferredQILLRToLLVM : impl::ConvertQILLRToLLVMBase<DeferredQILLRToLLVM> {
    void runOnOperation() override
    {
        getOperation()->emitError(
            "QILLR-to-LLVM is unavailable during the explicit-reference "
            "migration; backend adaptation is deferred to design prompt 10");
        signalPassFailure();
    }
};
} // namespace

std::unique_ptr<Pass> createConvertQILLRToLLVMPass()
{ return std::make_unique<DeferredQILLRToLLVM>(); }
} // namespace mlir

#pragma once

#include "mlir/Pass/Pass.h"

namespace mlir {

//===- Generated includes -------------------------------------------------===//

#define GEN_PASS_DECL_CONVERTQUANTUMTOQILLR
#include "quantum-mlir/Conversion/Passes.h.inc"

//===----------------------------------------------------------------------===//

std::unique_ptr<Pass> createConvertQuantumToQILLRPass();

} // namespace mlir

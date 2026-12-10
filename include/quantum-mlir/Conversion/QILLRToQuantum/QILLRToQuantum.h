#pragma once

#include "mlir/Pass/Pass.h"

namespace mlir {
#define GEN_PASS_DECL_CONVERTQILLRTOQUANTUM
#include "quantum-mlir/Conversion/Passes.h.inc"

std::unique_ptr<Pass> createConvertQILLRToQuantumPass();

namespace qillr {
/// Register conversion-owned external models without coupling core QILLR to
/// Quantum. The conversion pass also registers these as dependent extensions.
void registerStatePromotionModels(DialectRegistry &registry);
} // namespace qillr
} // namespace mlir

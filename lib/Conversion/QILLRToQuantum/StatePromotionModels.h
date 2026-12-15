//===- StatePromotionModels.h - Internal model registration -------*- C++
//-*-===//
#pragma once

namespace mlir {
class DialectRegistry;

namespace qillr {
/// Register conversion-owned gate and structured region models.
void registerGateStatePromotionModels(DialectRegistry &registry);
void registerSCFStatePromotionModels(DialectRegistry &registry);
} // namespace qillr
} // namespace mlir

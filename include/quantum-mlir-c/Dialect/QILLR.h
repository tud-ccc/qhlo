//===-- quantum-mlir-c/Dialect/QILLR.h - C API for QILLR dialect ---*- C-*-===//
//
// @author  Lars Schütze (lars.schuetze@tu-dresden.de)
//===----------------------------------------------------------------------===//

#ifndef QUANTUM_MLIR_C_DIALECT_QILLR_H
#define QUANTUM_MLIR_C_DIALECT_QILLR_H

#include "mlir-c/IR.h"
#include "mlir-c/Support.h"

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

MLIR_DECLARE_CAPI_DIALECT_REGISTRATION(QILLR, qillr);

//===---------------------------------------------------------------------===//
// QRegType
//===---------------------------------------------------------------------===//

/// Returns `true` if the given type is a qillr::QRegType dialect type.
MLIR_CAPI_EXPORTED bool mlirTypeIsAQRegType(MlirType type);

/// Creates a fixed-size QILLR register reference type.
MLIR_CAPI_EXPORTED MlirType mlirQRegTypeGet(MlirContext ctx, int64_t size);

/// Returns the register extent.
MLIR_CAPI_EXPORTED int64_t mlirQRegTypeGetSize(MlirType type);

//===---------------------------------------------------------------------===//
// RRegType
//===---------------------------------------------------------------------===//

/// Returns `true` if the given type is a qillr::RRegType dialect type.
MLIR_CAPI_EXPORTED bool mlirTypeIsARRegType(MlirType type);

/// Creates a fixed-size QILLR register reference type.
MLIR_CAPI_EXPORTED MlirType mlirRRegTypeGet(MlirContext ctx, int64_t size);

/// Returns the register extent.
MLIR_CAPI_EXPORTED int64_t mlirRRegTypeGetSize(MlirType type);

#ifdef __cplusplus
}
#endif

#endif // QUANTUM_MLIR_C_DIALECT_QILLR_H

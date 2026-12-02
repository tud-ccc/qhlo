//===- QILLR.cpp - C Interface for QILLR dialect --------------------------===//
//
// @author  Lars Schütze (lars.schuetze@tu-dresden.de)
//===----------------------------------------------------------------------===//

#include "quantum-mlir-c/Dialect/QILLR.h"

#include "mlir-c/IR.h"
#include "mlir/CAPI/Registration.h"
#include "mlir/IR/Location.h"
#include "quantum-mlir/Dialect/QILLR/IR/QILLRTypes.h"

using namespace mlir;
using namespace mlir::qillr;

MLIR_DEFINE_CAPI_DIALECT_REGISTRATION(QILLR, qillr, QILLRDialect)

//===---------------------------------------------------------------------===//
// QRegType
//===---------------------------------------------------------------------===//

bool mlirTypeIsAQRegType(MlirType type) { return isa<QRegType>(unwrap(type)); }

MlirType mlirQRegTypeGet(MlirContext ctx, int64_t size)
{
    return wrap(
        QRegType::getChecked(UnknownLoc::get(unwrap(ctx)), unwrap(ctx), size));
}

//===---------------------------------------------------------------------===//
// RRegType
//===---------------------------------------------------------------------===//

bool mlirTypeIsARRegType(MlirType type) { return isa<RRegType>(unwrap(type)); }

MlirType mlirRRegTypeGet(MlirContext ctx, int64_t size)
{
    return wrap(
        RRegType::getChecked(UnknownLoc::get(unwrap(ctx)), unwrap(ctx), size));
}

int64_t mlirQRegTypeGetSize(MlirType type)
{ return cast<QRegType>(unwrap(type)).getSize(); }

int64_t mlirRRegTypeGetSize(MlirType type)
{ return cast<RRegType>(unwrap(type)).getSize(); }

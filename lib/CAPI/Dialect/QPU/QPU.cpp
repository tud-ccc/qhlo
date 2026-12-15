//===- QILLR.cpp - C Interface for QILLR dialect --------------------------===//
//
// @author  Lars Schütze (lars.schuetze@tu-dresden.de)
//===----------------------------------------------------------------------===//

#include "quantum-mlir-c/Dialect/QPU.h"

#include "mlir-c/IR.h"
#include "mlir/CAPI/Registration.h"
#include "quantum-mlir/Dialect/QPU/IR/QPUAttributes.h"
#include "quantum-mlir/Dialect/QPU/IR/QPUBase.h"
#include "quantum-mlir/Dialect/QPU/IR/QPUTypes.h"

#include <mlir-c/BuiltinAttributes.h>
#include <mlir/IR/BuiltinAttributes.h>

using namespace mlir;
using namespace mlir::qpu;

MLIR_DEFINE_CAPI_DIALECT_REGISTRATION(QPU, qpu, QPUDialect)

//===---------------------------------------------------------------------===//
// MatchRuleAttr
//===---------------------------------------------------------------------===//

/// Returns `true` if the given attribute is a qpu::TargetAttr dialect
/// attribute.
bool mlirAttrIsATargetAttr(MlirAttribute attr)
{ return isa<TargetAttr>(unwrap(attr)); }

/// Creates an qpu::TargetAttr attribute.
MlirAttribute
mlirTargetAttrGet(MlirContext ctx, MlirAttribute qubits, MlirAttribute coupling)
{
    ArrayAttr arrAttr = cast<ArrayAttr>(unwrap(coupling));
    IntegerAttr intAttr = cast<IntegerAttr>(unwrap(qubits));
    return wrap(TargetAttr::get(unwrap(ctx), intAttr, arrAttr));
}

//===---------------------------------------------------------------------===//
// MeasurementType
//===---------------------------------------------------------------------===//

bool mlirTypeIsAQPUMeasurementType(MlirType type)
{ return isa<MeasurementType>(unwrap(type)); }

MlirType mlirQPUMeasurementTypeGet(MlirContext ctx, int64_t length)
{
    return wrap(
        MeasurementType::getChecked(
            UnknownLoc::get(unwrap(ctx)),
            unwrap(ctx),
            length));
}

int64_t mlirQPUMeasurementTypeGetSize(MlirType type)
{ return cast<MeasurementType>(unwrap(type)).getSize(); }

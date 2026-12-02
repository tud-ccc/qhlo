//===- DialectQILLR.cpp - Nanobind module for QILLR dialect API support --===//
//
// @author  Lars Schütze (lars.schuetze@tu-dresden.de)
//===----------------------------------------------------------------------===//

#include "mlir-c/IR.h"
#include "mlir-c/Support.h"
#include "mlir/Bindings/Python/Diagnostics.h"
#include "mlir/Bindings/Python/Nanobind.h"
#include "mlir/Bindings/Python/NanobindAdaptors.h"
#include "quantum-mlir-c/Dialect/QILLR.h"

namespace nb = nanobind;

using namespace mlir::python;
using namespace mlir::python::nanobind_adaptors;

static void populateDialectQILLRSubmodule(nb::module_ m)
{
    //===--------------------------------------------------------------------===//
    // QILLR dialect registration
    //===--------------------------------------------------------------------===//
    auto qillr = m.def_submodule("qillr");

    qillr.def(
        "register_dialect",
        [](MlirContext context, bool load) {
            MlirDialectHandle handle = mlirGetDialectHandle__qillr__();
            mlirDialectHandleRegisterDialect(handle, context);
            if (load) mlirDialectHandleLoadDialect(handle, context);
        },
        nb::arg("context").none() = nb::none(),
        nb::arg("load") = true);

    //===--------------------------------------------------------------------===//
    // QRegType
    //===--------------------------------------------------------------------===//
    auto qregType = mlir_type_subclass(m, "QRegType", mlirTypeIsAQRegType);

    qregType.def_classmethod(
        "get",
        [](nb::object cls, int64_t size, MlirContext context) {
            CollectDiagnosticsToStringScope scope(context);
            MlirType type = mlirQRegTypeGet(context, size);
            if (mlirTypeIsNull(type))
                throw nb::value_error(scope.takeMessage().c_str());
            return cls(type);
        },
        nb::arg("cls"),
        nb::arg("size"),
        nb::arg("context").none() = nb::none());

    qregType.def_property_readonly("size", mlirQRegTypeGetSize);

    //===--------------------------------------------------------------------===//
    // RRegType
    //===--------------------------------------------------------------------===//
    auto rregType = mlir_type_subclass(m, "RRegType", mlirTypeIsARRegType);

    rregType.def_classmethod(
        "get",
        [](nb::object cls, int64_t size, MlirContext context) {
            CollectDiagnosticsToStringScope scope(context);
            MlirType type = mlirRRegTypeGet(context, size);
            if (mlirTypeIsNull(type))
                throw nb::value_error(scope.takeMessage().c_str());
            return cls(type);
        },
        nb::arg("cls"),
        nb::arg("size"),
        nb::arg("context").none() = nb::none());
    rregType.def_property_readonly("size", mlirRRegTypeGetSize);
}

NB_MODULE(_mlirDialectsQILLR, m)
{
    m.doc() = "QILLR dialect.";

    populateDialectQILLRSubmodule(m);
}

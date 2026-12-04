/// Main entry point for the quantum-mlir optimizer driver.
///
/// @file
/// @author      Lars Schütze (lars.schuetze@tu-dresden.de)

#include "mlir/IR/Dialect.h"
#include "mlir/IR/MLIRContext.h"
#include "mlir/InitAllDialects.h"
#include "mlir/InitAllPasses.h"
#include "mlir/Tools/mlir-opt/MlirOptMain.h"
#include "quantum-mlir/Conversion/Passes.h"
#include "quantum-mlir/Dialect/QILLR/IR/QILLR.h"
#include "quantum-mlir/Dialect/QPU/IR/QPU.h"
#include "quantum-mlir/Dialect/Quantum/IR/Quantum.h"

#include <mlir/InitAllExtensions.h>

using namespace mlir;

#ifdef QUANTUM_INCLUDE_TESTS
void registerTestRegisterMappingPass();
void registerTestAffinePhasePasses();
#endif

int main(int argc, char* argv[])
{
    DialectRegistry registry;
    registerAllDialects(registry);

    registry.insert<quantum::QuantumDialect>();
    registry.insert<qpu::QPUDialect>();
    registry.insert<qillr::QILLRDialect>();

    registerAllPasses();
    qpu::registerQPUPasses();
    quantum::registerQuantumPasses();
    quantum::registerConversionPasses();
    qillr::registerQILLRPasses();

#ifdef QUANTUM_INCLUDE_TESTS
    registerTestRegisterMappingPass();
    registerTestAffinePhasePasses();
#endif

    registerAllExtensions(registry);

    return asMainReturnCode(
        MlirOptMain(argc, argv, "quantum-mlir optimizer driver\n", registry));
}

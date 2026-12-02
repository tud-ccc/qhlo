/// Propagates exact register mappings through SSA and control flow.

#include "quantum-mlir/Dialect/Quantum/Analysis/RegisterMappingAnalysis.h"

#include "quantum-mlir/Dialect/Quantum/Interfaces/InferRegisterMappingInterface.h"

#include <llvm/ADT/STLExtras.h>
#include <llvm/Support/Casting.h>

namespace mlir::quantum::dataflow {

LogicalResult RegisterMappingAnalysis::visitOperation(
    Operation* op,
    ArrayRef<const RegisterMappingLattice*> operands,
    ArrayRef<RegisterMappingLattice*> results)
{
    auto inferrable = llvm::dyn_cast<InferRegisterMappingInterface>(op);
    if (!inferrable) {
        setAllToEntryStates(results);
        return success();
    }

    auto mappings = llvm::map_to_vector(
        operands,
        [](const RegisterMappingLattice* lattice) {
            return lattice->getValue();
        });
    inferrable.inferResultMappings(
        mappings,
        [&](Value value, const RegisterMappingValue &mapping) {
            auto result = llvm::cast<OpResult>(value);
            assert(result.getOwner() == op);
            auto* lattice = results[result.getResultNumber()];
            propagateIfChanged(lattice, lattice->join(mapping));
        });
    return success();
}

} // namespace mlir::quantum::dataflow

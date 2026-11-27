/// Affine basis-support transfers for quantum primitives.

#include "quantum-mlir/Dialect/Quantum/Interfaces/InferAffineSupportInterface.h"

#include "quantum-mlir/Dialect/Quantum/IR/QuantumOps.h"
#include "quantum-mlir/Dialect/Quantum/Interfaces/InferAffineSupportInterface.cpp.inc"

#include <cassert>
#include <llvm/ADT/STLExtras.h>
#include <utility>

namespace mlir::quantum {

llvm::SmallVector<unsigned> AllocOp::getFreshQuantumResultIndices()
{ return {0}; }

llvm::SmallVector<unsigned> HOp::getFreshQuantumResultIndices() { return {0}; }

llvm::FailureOr<llvm::SmallVector<AffineSupportTuple>>
AllocOp::inferAffineSupport(
    const gf2::SymbolEnvironment &,
    llvm::ArrayRef<AffineSupportTuple>,
    llvm::ArrayRef<AffineSupportTuple> freshResults)
{ return llvm::SmallVector<AffineSupportTuple>{freshResults.front()}; }

llvm::FailureOr<llvm::SmallVector<AffineSupportTuple>> HOp::inferAffineSupport(
    const gf2::SymbolEnvironment &,
    llvm::ArrayRef<AffineSupportTuple>,
    llvm::ArrayRef<AffineSupportTuple> freshResults)
{ return llvm::SmallVector<AffineSupportTuple>{freshResults.front()}; }

llvm::FailureOr<llvm::SmallVector<AffineSupportTuple>> XOp::inferAffineSupport(
    const gf2::SymbolEnvironment &environment,
    llvm::ArrayRef<AffineSupportTuple> operands,
    llvm::ArrayRef<AffineSupportTuple>)
{
    AffineSupportTuple result;
    auto one = gf2::AffineExpr::one(environment);
    for (const auto &input : operands.front()) {
        auto expression = input.xorWith(one);
        if (llvm::failed(expression)) return llvm::failure();
        result.push_back(std::move(*expression));
    }
    return llvm::SmallVector<AffineSupportTuple>{std::move(result)};
}

llvm::FailureOr<llvm::SmallVector<AffineSupportTuple>>
CNOTOp::inferAffineSupport(
    const gf2::SymbolEnvironment &,
    llvm::ArrayRef<AffineSupportTuple> operands,
    llvm::ArrayRef<AffineSupportTuple>)
{
    assert(operands[0].size() == operands[1].size());
    AffineSupportTuple targets;
    for (size_t lane = 0; lane < operands[0].size(); ++lane) {
        auto expression = operands[1][lane].xorWith(operands[0][lane]);
        if (llvm::failed(expression)) return llvm::failure();
        targets.push_back(std::move(*expression));
    }
    return llvm::SmallVector<AffineSupportTuple>{
        operands[0],
        std::move(targets)};
}

llvm::FailureOr<llvm::SmallVector<AffineSupportTuple>>
SWAPOp::inferAffineSupport(
    const gf2::SymbolEnvironment &,
    llvm::ArrayRef<AffineSupportTuple> operands,
    llvm::ArrayRef<AffineSupportTuple>)
{ return llvm::SmallVector<AffineSupportTuple>{operands[1], operands[0]}; }

llvm::FailureOr<llvm::SmallVector<AffineSupportTuple>>
SplitOp::inferAffineSupport(
    const gf2::SymbolEnvironment &,
    llvm::ArrayRef<AffineSupportTuple> operands,
    llvm::ArrayRef<AffineSupportTuple>)
{
    llvm::SmallVector<AffineSupportTuple> results;
    size_t offset = 0;
    for (Value value : getResult()) {
        size_t width =
            static_cast<size_t>(cast<QubitType>(value.getType()).getSize());
        auto slice = llvm::ArrayRef<gf2::AffineExpr>(operands.front())
                         .slice(offset, width);
        results.emplace_back(slice.begin(), slice.end());
        offset += width;
    }
    return results;
}

llvm::FailureOr<llvm::SmallVector<AffineSupportTuple>>
MergeOp::inferAffineSupport(
    const gf2::SymbolEnvironment &,
    llvm::ArrayRef<AffineSupportTuple> operands,
    llvm::ArrayRef<AffineSupportTuple>)
{
    AffineSupportTuple result;
    for (const auto &tuple : operands) llvm::append_range(result, tuple);
    return llvm::SmallVector<AffineSupportTuple>{std::move(result)};
}

llvm::FailureOr<llvm::SmallVector<AffineSupportTuple>>
DeallocateOp::inferAffineSupport(
    const gf2::SymbolEnvironment &,
    llvm::ArrayRef<AffineSupportTuple>,
    llvm::ArrayRef<AffineSupportTuple>)
{ return llvm::SmallVector<AffineSupportTuple>{}; }

llvm::FailureOr<llvm::SmallVector<AffineSupportTuple>> RzOp::inferAffineSupport(
    const gf2::SymbolEnvironment &,
    llvm::ArrayRef<AffineSupportTuple> operands,
    llvm::ArrayRef<AffineSupportTuple>)
{ return llvm::SmallVector<AffineSupportTuple>{operands.front()}; }

llvm::FailureOr<llvm::SmallVector<AffineSupportTuple>> TOp::inferAffineSupport(
    const gf2::SymbolEnvironment &,
    llvm::ArrayRef<AffineSupportTuple> operands,
    llvm::ArrayRef<AffineSupportTuple>)
{ return llvm::SmallVector<AffineSupportTuple>{operands.front()}; }

llvm::FailureOr<llvm::SmallVector<AffineSupportTuple>>
TdgOp::inferAffineSupport(
    const gf2::SymbolEnvironment &,
    llvm::ArrayRef<AffineSupportTuple> operands,
    llvm::ArrayRef<AffineSupportTuple>)
{ return llvm::SmallVector<AffineSupportTuple>{operands.front()}; }

llvm::FailureOr<llvm::SmallVector<AffineSupportTuple>> SOp::inferAffineSupport(
    const gf2::SymbolEnvironment &,
    llvm::ArrayRef<AffineSupportTuple> operands,
    llvm::ArrayRef<AffineSupportTuple>)
{ return llvm::SmallVector<AffineSupportTuple>{operands.front()}; }

llvm::FailureOr<llvm::SmallVector<AffineSupportTuple>>
SdgOp::inferAffineSupport(
    const gf2::SymbolEnvironment &,
    llvm::ArrayRef<AffineSupportTuple> operands,
    llvm::ArrayRef<AffineSupportTuple>)
{ return llvm::SmallVector<AffineSupportTuple>{operands.front()}; }
} // namespace mlir::quantum

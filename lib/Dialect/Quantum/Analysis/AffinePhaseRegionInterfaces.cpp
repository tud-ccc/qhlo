/// Extracts typed conditional edges and implicit captures.

#include "quantum-mlir/Dialect/Quantum/Analysis/AffinePhaseRegionInterfaces.h"

#include <llvm/ADT/STLExtras.h>
#include <llvm/ADT/SetVector.h>
#include <mlir/Interfaces/ControlFlowInterfaces.h>
#include <mlir/Transforms/RegionUtils.h>
#include <numeric>

namespace mlir::quantum {

static llvm::FailureOr<AffinePhaseEdgeMapping> entryMapping(
    ValueRange inputs,
    ValueRange forwarded,
    ValueRange targets,
    llvm::ArrayRef<Value> captures)
{
    if (forwarded.size() != targets.size()) return llvm::failure();
    llvm::SmallVector<size_t> ports;
    llvm::SmallVector<Type> targetTypes(targets.getTypes());
    for (Value value : llvm::concat<const Value>(forwarded, captures)) {
        auto found = llvm::find(inputs, value);
        if (found == inputs.end()) return llvm::failure();
        ports.push_back(found - inputs.begin());
    }
    for (Value value : captures) targetTypes.push_back(value.getType());
    return AffinePhaseEdgeMapping::create(
        inputs.getTypes(),
        targetTypes,
        ports);
}

llvm::FailureOr<AffinePhaseIfInterface>
AffinePhaseIfInterface::create(scf::IfOp operation)
{
    if (!operation || operation->getNumRegions() != 2
        || !operation.getThenRegion().hasOneBlock()
        || (operation.getElseRegion().empty() && operation.getNumResults()))
        return llvm::failure();
    for (Region &region : operation->getRegions()) {
        if (region.empty()) continue;
        if (!region.hasOneBlock() || region.front().getNumArguments()
            || region.front().empty()
            || !isa<scf::YieldOp>(region.front().getTerminator()))
            return llvm::failure();
    }
    AffinePhaseIfInterface result;
    llvm::SetVector<Value> captures;
    getUsedValuesDefinedAbove(operation->getRegions(), captures);
    result.captures.assign(captures.begin(), captures.end());
    llvm::SetVector<Value> inputs;
    inputs.insert_range(operation->getOperands());
    inputs.insert_range(captures);
    result.inputs.assign(inputs.begin(), inputs.end());

    auto branch = cast<RegionBranchOpInterface>(operation.getOperation());
    llvm::SmallVector<RegionSuccessor> successors;
    branch.getSuccessorRegions(RegionBranchPoint::parent(), successors);
    for (RegionSuccessor successor : successors) {
        auto forwarded =
            branch.getSuccessorOperands(RegionBranchPoint::parent(), successor);
        auto targets = branch.getSuccessorInputs(successor);
        if (successor.isOperation()) {
            if (successor.getSuccessorOp() != operation.getOperation()
                || !operation.getElseRegion().empty())
                return llvm::failure();
            auto edge = entryMapping(result.inputs, forwarded, targets, {});
            if (llvm::failed(edge)) return llvm::failure();
            result.parentEdge = std::move(*edge);
            continue;
        }
        auto* region = successor.getSuccessor();
        if (region->getParentOp() != operation.getOperation())
            return llvm::failure();
        auto entry =
            entryMapping(result.inputs, forwarded, targets, result.captures);
        if (llvm::failed(entry)) return llvm::failure();
        auto terminator = cast<RegionBranchTerminatorOpInterface>(
            region->front().getTerminator());
        RegionSuccessor parent(operation.getOperation());
        auto yielded = terminator.getSuccessorOperands(parent);
        auto outputs = branch.getSuccessorInputs(parent);
        llvm::SmallVector<size_t> ports(yielded.size());
        std::iota(ports.begin(), ports.end(), 0);
        auto exit = AffinePhaseEdgeMapping::create(
            yielded.getTypes(),
            outputs.getTypes(),
            ports);
        if (llvm::failed(exit)) return llvm::failure();
        result.arms.push_back({region, std::move(*entry), std::move(*exit)});
    }
    return result;
}

} // namespace mlir::quantum

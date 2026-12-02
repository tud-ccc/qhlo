/// Propagates exact register mappings through SSA and control flow.

#include "quantum-mlir/Dialect/Quantum/Analysis/RegisterMappingAnalysis.h"

#include "quantum-mlir/Dialect/Quantum/IR/QuantumTypes.h"
#include "quantum-mlir/Dialect/Quantum/Interfaces/InferRegisterMappingInterface.h"

#include <llvm/ADT/SCCIterator.h>
#include <llvm/ADT/STLExtras.h>
#include <llvm/Support/Casting.h>
#include <mlir/Analysis/CallGraph.h>
#include <mlir/Analysis/DataFlow/DeadCodeAnalysis.h>
#include <utility>

namespace mlir::quantum::dataflow {
namespace {

/// Substitute logical selections of callee formals with actual provenance.
RegisterMappingValue instantiateMapping(
    const RegisterMappingValue &summary,
    Block &entry,
    llvm::ArrayRef<RegisterMappingValue> arguments)
{
    if (!summary.isKnown()) return summary;
    RegisterMapping result;
    bool pending = false;
    for (const auto &segment : summary.getMapping().getSegments()) {
        auto formal = llvm::dyn_cast<BlockArgument>(segment.getOrigin());
        // Local allocations cannot be represented by the caller's arguments.
        if (!formal || formal.getOwner() != &entry
            || formal.getArgNumber() >= arguments.size())
            return RegisterMappingValue::unknown();
        const auto &actual = arguments[formal.getArgNumber()];
        if (actual.isUnknown()) return RegisterMappingValue::unknown();
        if (actual.isUninitialized()) {
            pending = true;
            continue;
        }
        auto selection = actual.getMapping().select(
            segment.getStart(),
            segment.getStop(),
            segment.getStride());
        if (llvm::failed(selection)) return RegisterMappingValue::unknown();
        auto combined = result.concat(*selection);
        if (llvm::failed(combined)) return RegisterMappingValue::unknown();
        result = std::move(*combined);
    }
    if (pending) return {};
    return RegisterMappingValue::known(std::move(result));
}

} // namespace

LogicalResult RegisterMappingAnalysis::initialize(Operation* top)
{
    root = top;
    recursiveCallables.clear();
    // Reuse MLIR's call graph and LLVM's SCC traversal to identify recursion.
    const CallGraph graph(top);
    for (auto component = llvm::scc_begin(&graph); !component.isAtEnd();
         ++component) {
        if (!component.hasCycle()) continue;
        for (auto* node : *component)
            if (!node->isExternal())
                recursiveCallables.insert(
                    node->getCallableRegion()->getParentOp());
    }
    return SparseForwardDataFlowAnalysis::initialize(top);
}

void RegisterMappingAnalysis::setToEntryState(RegisterMappingLattice* lattice)
{
    // The base initialization also calls this before visiting a callable root.
    // Initialize formals with symbolic origins: joining a known mapping into an
    // already unknown entry state cannot recover precision.
    RegisterMappingValue value = RegisterMappingValue::unknown();
    auto argument = llvm::dyn_cast<BlockArgument>(lattice->getAnchor());
    if (argument && argument.getOwner()->isEntryBlock()) {
        auto callable = llvm::dyn_cast<CallableOpInterface>(
            argument.getOwner()->getParentOp());
        auto type = llvm::dyn_cast<QubitType>(argument.getType());
        if (callable && type
            && callable.getCallableRegion()
                   == argument.getOwner()->getParent()) {
            auto segment =
                RegisterSegment::get(argument, 0, type.getSize() - 1);
            if (succeeded(segment)) {
                auto mapping = RegisterMapping::get({*segment});
                value = RegisterMappingValue::known(std::move(*mapping));
            }
        }
    }
    propagateIfChanged(lattice, lattice->join(value));
}

void RegisterMappingAnalysis::visitCallableOperation(
    CallableOpInterface,
    ArrayRef<mlir::dataflow::AbstractSparseLattice*> arguments)
{
    for (auto* argument : arguments)
        setToEntryState(static_cast<RegisterMappingLattice*>(argument));
}

LogicalResult RegisterMappingAnalysis::visitCallOperation(
    CallOpInterface call,
    ArrayRef<const mlir::dataflow::AbstractSparseLattice*>,
    ArrayRef<mlir::dataflow::AbstractSparseLattice*> results)
{
    auto unknownResults = [&]() {
        for (auto* result : results)
            setToEntryState(static_cast<RegisterMappingLattice*>(result));
        return success();
    };
    auto callable =
        llvm::dyn_cast_if_present<CallableOpInterface>(call.resolveCallable());
    if (!getSolverConfig().isInterprocedural() || !callable)
        return unknownResults();
    auto* region = callable.getCallableRegion();
    if (!region || region->empty()
        || recursiveCallables.contains(callable.getOperation())
        || (callable.getOperation() != root
            && !root->isAncestor(callable.getOperation())))
        return unknownResults();
    auto &entry = region->front();
    if (entry.getNumArguments() != call.getArgOperands().size())
        return unknownResults();

    auto* point = getProgramPointAfter(call);
    // DeadCodeAnalysis maintains the live return sites and notifies this call
    // when another site becomes executable or cannot be resolved.
    const auto* returns =
        getOrCreateFor<mlir::dataflow::PredecessorState>(point, point);
    if (!returns->allPredecessorsKnown()) return unknownResults();
    auto arguments =
        llvm::map_to_vector(call.getArgOperands(), [&](Value actual) {
            return getLatticeElementFor(point, actual)->getValue();
        });
    for (Operation* terminator : returns->getKnownPredecessors()) {
        if (terminator->getParentRegion() != region
            || !terminator->hasTrait<OpTrait::ReturnLike>()
            || terminator->getNumOperands() != results.size())
            return unknownResults();
        for (auto [index, result] : llvm::enumerate(results)) {
            auto* lattice = static_cast<RegisterMappingLattice*>(result);
            if (!llvm::isa<QubitType>(call->getResult(index).getType())) {
                setToEntryState(lattice);
                continue;
            }
            // This dependency revisits the call when its callee's return
            // mapping changes, including changes propagated through nested
            // calls.
            const auto &summary =
                getLatticeElementFor(point, terminator->getOperand(index))
                    ->getValue();
            auto mapping = instantiateMapping(summary, entry, arguments);
            propagateIfChanged(lattice, lattice->join(mapping));
        }
    }
    return success();
}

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
            // Use the same monotone join for all results, including those
            // yielded through branches and loop backedges.
            propagateIfChanged(lattice, lattice->join(mapping));
        });
    return success();
}

} // namespace mlir::quantum::dataflow

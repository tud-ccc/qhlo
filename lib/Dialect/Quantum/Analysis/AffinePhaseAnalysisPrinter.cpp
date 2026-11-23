/// Prints affine-phase analysis observations.
///
/// @file

#include "quantum-mlir/Dialect/Quantum/Analysis/AffinePhaseAnalysis.h"
#include "quantum-mlir/Dialect/Quantum/IR/QuantumOps.h"

#include <cassert>
#include <llvm/ADT/DenseSet.h>
#include <llvm/ADT/STLExtras.h>

namespace mlir::quantum {

static void printPredicateTuple(
    llvm::raw_ostream &stream,
    llvm::ArrayRef<AffineExprRef> predicates,
    llvm::ArrayRef<size_t> symbols)
{
    stream << "[";
    llvm::interleaveComma(predicates, stream, [&](const auto &predicate) {
        bool any = false;
        for (auto [display, symbol] : llvm::enumerate(symbols)) {
            auto coefficient = predicate->getCoefficient(symbol);
            assert(
                llvm::succeeded(coefficient)
                && "Display symbols belong to the circuit scope");
            if (!*coefficient) continue;
            if (any) stream << " ^ ";
            stream << "s" << display;
            any = true;
        }
        if (predicate->getConstant()) {
            if (any) stream << " ^ ";
            stream << "1";
        } else if (!any)
            stream << "0";
    });
    stream << "]";
}

void AffinePhaseAnalysis::print(llvm::raw_ostream &stream, size_t circuitIndex)
{
    auto result = analyze();
    auto coverage = failed(result) ? *getFailure()
                                   : AffinePhaseCoverageResult{
                                         AffinePhaseCoverage::Supported,
                                         nullptr,
                                         {}};
    auto root = circuit;
    stream << "affine-phase circuit #" << circuitIndex << " ";
    auto name =
        root ? root->getAttrOfType<StringAttr>("sym_name") : StringAttr();
    if (name)
        stream << FlatSymbolRefAttr::get(name);
    else
        stream << "<missing>";
    stream << ": ";
    switch (coverage.coverage) {
    case AffinePhaseCoverage::Supported: stream << "supported\n"; break;
    case AffinePhaseCoverage::Deferred: stream << "deferred\n"; break;
    case AffinePhaseCoverage::Ineligible: stream << "ineligible\n"; break;
    }
    if (coverage.coverage != AffinePhaseCoverage::Supported) {
        stream << "  reason: " << coverage.reason;
        if (coverage.operation) {
            stream << " [";
            bool found = false;
            if (root && root->getNumRegions() == 1
                && root->getRegion(0).hasOneBlock())
                for (auto [index, operation] :
                     llvm::enumerate(root->getRegion(0).front()))
                    if (&operation == coverage.operation) {
                        stream << "op" << index << " ";
                        found = true;
                        break;
                    }
            if (!found) stream << "circuit ";
            stream << coverage.operation->getName() << "]";
        }
        stream << "\n";
        return;
    }

    llvm::DenseMap<Value, std::string> names;
    llvm::SmallVector<Value> quantumValues;
    llvm::SmallVector<size_t> symbols;
    auto &block = root.getBody().front();
    for (auto [index, argument] : llvm::enumerate(block.getArguments())) {
        names.try_emplace(argument, "%arg" + std::to_string(index));
        if (isa<QubitType>(argument.getType()))
            quantumValues.push_back(argument);
    }
    for (auto [index, operation] : llvm::enumerate(block))
        for (auto [resultIndex, value] :
             llvm::enumerate(operation.getResults())) {
            names.try_emplace(
                value,
                "%op" + std::to_string(index) + "."
                    + std::to_string(resultIndex));
            if (isa<QubitType>(value.getType())) quantumValues.push_back(value);
        }
    // Name symbols by IR origin, independently of query order.
    for (Value value : quantumValues) {
        auto record = freshLanes.find(value);
        if (record == freshLanes.end()) continue;
        for (auto [lane, symbol] : llvm::enumerate(record->second.symbols)) {
            stream << "  symbol s" << symbols.size() << " = "
                   << names.lookup(value) << "[" << lane << "] (";
            if (auto* operation = value.getDefiningOp())
                stream << operation->getName();
            else
                stream << "entry";
            stream << ")\n";
            symbols.push_back(symbol);
        }
    }
    for (Value value : quantumValues) {
        const auto* state = lookupBundle(value)->lookup(value);
        assert(state && "Complete analysis populated each quantum value");
        stream << "  value " << names.lookup(value) << " (";
        if (auto* operation = value.getDefiningOp())
            stream << operation->getName();
        else
            stream << "entry";
        stream << ") = ";
        printPredicateTuple(stream, state->lanes, symbols);
        stream << "\n";
    }
    auto candidates = collectPhaseCandidates().candidates;
    size_t references = 0;
    llvm::DenseSet<const gf2::AffineExpr*> unique;
    size_t index = 0;
    for (auto [position, operation] : llvm::enumerate(block)) {
        if (!getAffinePhaseGateKind(&operation)) continue;
        const auto &candidate = candidates[index];
        auto metadata = *getAffinePhaseGateMetadata(&operation);
        references += candidate.predicates.size();
        for (const auto &lane : candidate.predicates) unique.insert(lane.get());
        stream << "  candidate #" << index++ << " op" << position << " "
               << operation.getName() << " context=straight-line predicates=";
        printPredicateTuple(stream, candidate.predicates, symbols);
        if (const auto* rz = std::get_if<RzPhaseMetadata>(&metadata)) {
            stream << " theta=" << names.lookup(rz->theta);
            if (auto* producer = rz->theta.getDefiningOp())
                stream << " (" << producer->getName() << ")";
        } else if (const auto* native = std::get_if<TPhaseMetadata>(&metadata))
            stream << " adjoint=" << native->adjointOperationName;
        else if (const auto* native = std::get_if<TdgPhaseMetadata>(&metadata))
            stream << " adjoint=" << native->adjointOperationName;
        else
            stream << " native=S";
        stream << "\n";
    }
    stream << "  stats visits=" << statistics.visits
           << " state-changes=" << statistics.stateChanges
           << " lookups=" << statistics.lookups
           << " symbols=" << environment.getNumSymbols()
           << " expressions=" << storage.getStatistics().uniqueExpressions
           << " candidates=" << candidates.size()
           << " predicate-refs=" << references
           << " unique-predicates=" << unique.size() << "\n";
}

} // namespace mlir::quantum

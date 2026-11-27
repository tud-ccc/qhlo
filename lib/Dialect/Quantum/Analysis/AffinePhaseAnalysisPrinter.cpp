/// Prints affine-phase analysis observations.
///
/// @file

#include "quantum-mlir/Dialect/Quantum/Analysis/AffinePhaseAnalysis.h"
#include "quantum-mlir/Dialect/Quantum/IR/QuantumOps.h"

#include <cassert>
#include <llvm/ADT/DenseSet.h>
#include <llvm/ADT/STLExtras.h>
#include <mlir/Dialect/SCF/IR/SCF.h>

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
    auto root = circuit;
    stream << "affine-phase circuit #" << circuitIndex << " ";
    auto name =
        root ? root->getAttrOfType<StringAttr>("sym_name") : StringAttr();
    if (name)
        stream << FlatSymbolRefAttr::get(name);
    else
        stream << "<missing>";
    stream << ": ";
    stream << (failed(result) ? "failed\n" : "supported\n");
    if (failed(result)) {
        const auto &failure = *getFailure();
        stream << "  reason: " << failure.reason;
        if (failure.operation) {
            stream << " [";
            bool found = false;
            if (root && root->getNumRegions() == 1
                && root->getRegion(0).hasOneBlock())
                for (auto [index, operation] :
                     llvm::enumerate(root->getRegion(0).front()))
                    if (&operation == failure.operation) {
                        stream << "op" << index << " ";
                        found = true;
                        break;
                    }
            if (!found) stream << "circuit ";
            stream << failure.operation->getName() << "]";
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
        auto* producer = value.getDefiningOp();
        if (producer && !isa<AllocOp, HOp, scf::IfOp>(producer)) continue;
        auto* state = lookupTuple(value);
        for (auto [lane, predicate] :
             llvm::enumerate(state->lookup(value)->lanes)) {
            size_t symbol = 0;
            while (symbol < getEnvironment().getNumSymbols()
                   && !*predicate->getCoefficient(symbol))
                ++symbol;
            assert(
                symbol < getEnvironment().getNumSymbols()
                && "Origin is a variable");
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
        const auto* state = lookupTuple(value)->lookup(value);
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
    auto collected = collectPhaseCandidates();
    assert(succeeded(collected) && "Analysis succeeded before collection");
    const auto &candidates = *collected;
    size_t references = 0;
    llvm::DenseSet<const gf2::AffineExpr*> unique;
    for (auto [index, candidate] : llvm::enumerate(candidates)) {
        references += candidate.predicates.size();
        for (const auto &lane : candidate.predicates) unique.insert(lane.get());
        llvm::SmallVector<size_t> coordinates;
        auto count =
            candidate.context->getSignature().getEnvironment().getNumSymbols();
        for (size_t i = 0; i < count; ++i) coordinates.push_back(i);
        stream << "  candidate #" << index << " "
               << candidate.operation->getName() << " predicates=";
        printPredicateTuple(stream, candidate.predicates, coordinates);
        if (auto rotation = dyn_cast<RzOp>(candidate.operation)) {
            stream << " theta=";
            rotation.getTheta().printAsOperand(stream, OpPrintingFlags());
        }
        stream << "\n";
    }
    stream << "  stats visits=" << statistics.visits
           << " state-changes=" << statistics.stateChanges
           << " lookups=" << statistics.lookups
           << " symbols=" << getEnvironment().getNumSymbols()
           << " expressions=" << storage.getStatistics().uniqueExpressions
           << " candidates=" << candidates.size()
           << " predicate-refs=" << references
           << " unique-predicates=" << unique.size() << "\n";
}

} // namespace mlir::quantum

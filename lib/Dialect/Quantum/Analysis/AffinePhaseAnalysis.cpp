//===- AffinePhaseAnalysis.cpp - Circuit affine phase analysis
//----------------===//

#include "quantum-mlir/Dialect/Quantum/Analysis/AffinePhaseAnalysis.h"

#include "quantum-mlir/Dialect/Quantum/IR/QuantumOps.h"

#include <algorithm>
#include <cassert>
#include <deque>
#include <llvm/ADT/DenseSet.h>
#include <llvm/ADT/STLExtras.h>
#include <mlir/Interfaces/CallInterfaces.h>
#include <mlir/Interfaces/SideEffectInterfaces.h>
#include <optional>
#include <utility>

namespace mlir::quantum {

static AffinePhaseCoverageResult ineligible(Operation* op, std::string reason)
{ return {AffinePhaseCoverage::Ineligible, op, std::move(reason)}; }

static AffinePhaseCoverageResult deferred(Operation* op, std::string reason)
{ return {AffinePhaseCoverage::Deferred, op, std::move(reason)}; }

static bool isClassicalScalar(Type type)
{ return isa<IntegerType, FloatType, IndexType>(type); }

static bool isQubit(Type type)
{
    auto qubit = dyn_cast<QubitType>(type);
    return qubit && qubit.getSize() > 0;
}

static bool isBoundaryType(Type type)
{ return isQubit(type) || isClassicalScalar(type); }

static AffinePhaseCoverageResult classify(Operation* op)
{
    if (isa<qpu::CircuitOp, qpu::QPUModuleOp>(op))
        return deferred(op, "nested circuit ownership is analyzed separately");
    if (isa<GateOp, GateCallOp, ReturnOp, CallOpInterface>(op))
        return deferred(
            op,
            "gate definitions, calls, and returns require summary support");

    bool known =
        isa<AllocOp,
            DeallocateOp,
            SplitOp,
            MergeOp,
            XOp,
            CNOTOp,
            HOp,
            RzOp,
            TOp,
            TdgOp,
            SOp,
            qpu::ReturnOp>(op);
    if (!known) {
        auto dialect = op->getName().getDialectNamespace();
        if (dialect == "quantum" || dialect == "qpu")
            return ineligible(
                op,
                "quantum primitive or effect is outside the eligible set");
        if (op->getNumRegions() || op->getNumSuccessors()
            || op->hasTrait<OpTrait::IsTerminator>())
            return deferred(
                op,
                "region or CFG structure requires summary support");
        if (!llvm::all_of(op->getOperandTypes(), isClassicalScalar)
            || !llvm::all_of(op->getResultTypes(), isClassicalScalar))
            return ineligible(
                op,
                "classical operation has unsupported operand/result types");
        if (!isPure(op))
            return ineligible(
                op,
                "classical operation is not provably pure and speculatable");
        return {
            AffinePhaseCoverage::Supported,
            nullptr,
            "supported classical operation"};
    }

    return {
        AffinePhaseCoverage::Supported,
        nullptr,
        "supported quantum bookkeeping or gate"};
}

std::optional<AffinePhaseGateKind> getAffinePhaseGateKind(Operation* operation)
{
    if (!operation || !isa<RzOp, TOp, TdgOp, SOp>(operation))
        return std::nullopt;
    if (isa<RzOp>(operation)) return AffinePhaseGateKind::Rz;
    if (isa<TOp>(operation)) return AffinePhaseGateKind::T;
    if (isa<TdgOp>(operation)) return AffinePhaseGateKind::Tdg;
    return AffinePhaseGateKind::S;
}

std::optional<AffinePhaseGateMetadata>
getAffinePhaseGateMetadata(Operation* operation)
{
    auto kind = getAffinePhaseGateKind(operation);
    if (!kind) return std::nullopt;
    switch (*kind) {
    case AffinePhaseGateKind::Rz:
        return RzPhaseMetadata{cast<RzOp>(operation).getTheta()};
    case AffinePhaseGateKind::T:
        return TPhaseMetadata{TOp::getAdjointOperationName()};
    case AffinePhaseGateKind::Tdg:
        return TdgPhaseMetadata{TdgOp::getAdjointOperationName()};
    case AffinePhaseGateKind::S: return SPhaseMetadata{};
    }
    llvm_unreachable("All eligible phase kinds are handled");
}

static bool validPhaseEvent(const AffinePhaseEvent &event)
{
    if (!event.context || !event.operation || event.predicates.empty())
        return false;
    auto root = event.context->circuit;
    if (!root || root->getNumRegions() != 1 || !root->getRegion(0).hasOneBlock()
        || event.operation->getBlock() != &root->getRegion(0).front()
        || !getAffinePhaseGateKind(event.operation))
        return false;
    if (event.predicates.size()
        != static_cast<size_t>(
            cast<QubitType>(event.operation->getOperand(0).getType())
                .getSize()))
        return false;
    return llvm::all_of(event.predicates, [](const auto &lane) {
        return bool(lane);
    });
}

static llvm::FailureOr<gf2::GF2AffineRelation> phaseQueryContext(
    const AffinePhaseEvent &event,
    const gf2::GF2AffineRelation* restriction)
{
    if (!validPhaseEvent(event)) return llvm::failure();
    const auto &context = event.context->relation;
    if (restriction) return context.intersect(*restriction);
    return context;
}

llvm::FailureOr<gf2::PredicateProof> provePhasePredicatesEqual(
    const AffinePhaseEvent &left,
    const AffinePhaseEvent &right,
    const gf2::GF2AffineRelation* restriction)
{
    if (!validPhaseEvent(right) || left.context != right.context
        || left.predicates.size() != right.predicates.size())
        return llvm::failure();
    auto context = phaseQueryContext(left, restriction);
    if (llvm::failed(context)) return llvm::failure();
    bool allProven = true;
    for (size_t lane = 0; lane < left.predicates.size(); ++lane) {
        auto proof = context->proveEqual(
            *left.predicates[lane],
            *right.predicates[lane]);
        if (llvm::failed(proof)) return llvm::failure();
        allProven &= *proof == gf2::PredicateProof::Proven;
    }
    // Validate all lanes before returning, even if an earlier lane disproves
    // equality or the context is bottom. Invalid inputs are not vacuous proofs.
    if (context->isBottom()) return gf2::PredicateProof::Unreachable;
    return allProven ? gf2::PredicateProof::Proven
                     : gf2::PredicateProof::NotProven;
}

llvm::FailureOr<gf2::PredicateProof> provePhasePredicatesZero(
    const AffinePhaseEvent &event,
    const gf2::GF2AffineRelation* restriction)
{
    auto context = phaseQueryContext(event, restriction);
    if (llvm::failed(context)) return llvm::failure();
    bool allProven = true;
    for (const auto &lane : event.predicates) {
        auto proof = context->proveZero(*lane);
        if (llvm::failed(proof)) return llvm::failure();
        allProven &= *proof == gf2::PredicateProof::Proven;
    }
    if (context->isBottom()) return gf2::PredicateProof::Unreachable;
    return allProven ? gf2::PredicateProof::Proven
                     : gf2::PredicateProof::NotProven;
}

// Execution currently models one straight-line block. Keep this limitation at
// the execution boundary; operation validity belongs to the IR verifiers.
static AffinePhaseCoverageResult executionBoundary(qpu::CircuitOp circuit)
{
    if (!circuit) return ineligible(nullptr, "missing circuit root");
    if (!circuit.getBody().hasOneBlock())
        return deferred(
            circuit,
            "execution requires a single straight-line block");
    auto type = circuit.getFunctionType();
    if (!llvm::all_of(type.getInputs(), isBoundaryType)
        || !llvm::all_of(type.getResults(), isBoundaryType))
        return ineligible(circuit, "unsupported circuit boundary types");
    return {
        AffinePhaseCoverage::Supported,
        nullptr,
        "supported execution boundary"};
}

bool AffinePhaseAnalysis::hasCompatibleFreshLanes(Value value) const
{
    auto found = freshLanes.find(value);
    return found == freshLanes.end()
           || found->second.lanes.size()
                  == static_cast<size_t>(
                      cast<QubitType>(value.getType()).getSize());
}

AffineLaneTuple AffinePhaseAnalysis::getOrCreateFreshLanes(Value value)
{
    auto found = freshLanes.find(value);
    if (found != freshLanes.end()) return found->second.lanes;
    FreshLaneRecord record;
    auto width = cast<QubitType>(value.getType()).getSize();
    for (int64_t lane = 0; lane < width; ++lane) {
        auto symbol = environment.addSymbol();
        record.symbols.push_back(symbol);
        auto expression = gf2::AffineExpr::variable(environment, symbol);
        assert(llvm::succeeded(expression) && "Newly appended symbol is valid");
        record.lanes.push_back(storage.intern(*expression));
    }
    auto lanes = record.lanes;
    freshLanes.try_emplace(value, std::move(record));
    return lanes;
}

AffineLaneTransferResult AffinePhaseAnalysis::seedEntry()
{
    auto coverage = executionBoundary(circuit);
    if (coverage.coverage != AffinePhaseCoverage::Supported)
        return {coverage, {}};
    auto root = circuit;
    auto &block = root.getBody().front();
    // Validate every existing record before allocating any new symbols. IR
    // mutation after seeding requires a new analysis owner, not a basis change.
    for (BlockArgument argument : block.getArguments())
        if (isa<QubitType>(argument.getType())
            && !hasCompatibleFreshLanes(argument))
            return {
                ineligible(
                    root,
                    "entry lane width changed after seeding; create a new "
                    "analysis"),
                {}};
    llvm::SmallVector<AffineQuantumValueState> values;
    for (BlockArgument argument : block.getArguments())
        if (isa<QubitType>(argument.getType()))
            values.push_back({argument, getOrCreateFreshLanes(argument)});
    return {
        {AffinePhaseCoverage::Supported, nullptr, "seeded quantum entry lanes"},
        std::move(values)
    };
}

AffinePhaseCoverageResult
AffinePhaseAnalysis::checkOperation(Operation* operation) const
{
    auto root = circuit;
    if (!operation || !root || operation->getParentOp() != root)
        return ineligible(
            operation ? operation : root.getOperation(),
            "operation is outside this circuit");
    auto support = classify(operation);
    if (support.coverage != AffinePhaseCoverage::Supported) return support;
    // NoClone is a marker, not an IR verifier. A straight-line transfer must
    // consume each quantum operand uniquely, including disposal and return.
    for (Value operand : operation->getOperands())
        if (isa<QubitType>(operand.getType()) && !operand.hasOneUse())
            return ineligible(
                operation,
                "straight-line execution requires uniquely consumed qubit "
                "operands");
    return support;
}

AffinePhaseCoverageResult AffinePhaseAnalysis::validateLaneOperands(
    Operation* operation,
    llvm::ArrayRef<AffineLaneTuple> operands) const
{
    size_t index = 0;
    for (Value operand : operation->getOperands()) {
        if (!isa<QubitType>(operand.getType())) continue;
        if (index >= operands.size()
            || operands[index].size()
                   != static_cast<size_t>(
                       cast<QubitType>(operand.getType()).getSize()))
            return ineligible(
                operation,
                "quantum operand tuple arity or lane width is invalid");
        for (const auto &lane : operands[index])
            if (!lane || !(lane->getEnvironment() == environment))
                return ineligible(
                    operation,
                    "lane handle is null or belongs to an incompatible "
                    "scope");
        ++index;
    }
    if (index != operands.size())
        return ineligible(operation, "too many quantum operand tuples");

    return {
        AffinePhaseCoverage::Supported,
        nullptr,
        "compatible quantum operand tuples"};
}

AffineLaneTransferResult AffinePhaseAnalysis::transferBookkeeping(
    Operation* operation,
    llvm::ArrayRef<AffineLaneTuple> operands)
{
    auto coverage = checkOperation(operation);
    if (coverage.coverage != AffinePhaseCoverage::Supported)
        return {coverage, {}};
    if (!isa<AllocOp, SplitOp, MergeOp, DeallocateOp, qpu::ReturnOp>(operation))
        return {
            deferred(
                operation,
                "operation is not implemented by the bookkeeping helper"),
            {}};
    auto validation = validateLaneOperands(operation, operands);
    if (validation.coverage != AffinePhaseCoverage::Supported)
        return {validation, {}};

    llvm::SmallVector<AffineQuantumValueState> values;
    if (isa<AllocOp>(operation)) {
        Value value = operation->getResult(0);
        if (!hasCompatibleFreshLanes(value))
            return {
                ineligible(
                    operation,
                    "allocation lane width changed after seeding; create a new "
                    "analysis"),
                {}};
        values.push_back({value, getOrCreateFreshLanes(value)});
    } else if (isa<SplitOp>(operation)) {
        size_t offset = 0;
        for (Value value : operation->getResults()) {
            size_t width =
                static_cast<size_t>(cast<QubitType>(value.getType()).getSize());
            auto slice = llvm::ArrayRef<AffineExprRef>(operands.front())
                             .slice(offset, width);
            values.push_back(
                {value, AffineLaneTuple(slice.begin(), slice.end())});
            offset += width;
        }
    } else if (isa<MergeOp>(operation)) {
        AffineLaneTuple lanes;
        for (const auto &operand : operands) llvm::append_range(lanes, operand);
        values.push_back({operation->getResult(0), std::move(lanes)});
    }
    return {
        {AffinePhaseCoverage::Supported,
         nullptr, "completed quantum bookkeeping transfer"},
        std::move(values)
    };
}

AffineLaneTransferResult AffinePhaseAnalysis::transferGate(
    Operation* operation,
    llvm::ArrayRef<AffineLaneTuple> operands)
{
    auto coverage = checkOperation(operation);
    if (coverage.coverage != AffinePhaseCoverage::Supported)
        return {coverage, {}};
    if (!isa<XOp, CNOTOp, HOp>(operation))
        return {
            deferred(
                operation,
                "operation is not implemented by the X/CNOT/H helper"),
            {}};
    auto validation = validateLaneOperands(operation, operands);
    if (validation.coverage != AffinePhaseCoverage::Supported)
        return {validation, {}};

    llvm::SmallVector<AffineQuantumValueState> values;
    if (isa<HOp>(operation)) {
        Value value = operation->getResult(0);
        if (!hasCompatibleFreshLanes(value))
            return {
                ineligible(
                    operation,
                    "Hadamard lane width changed after seeding; create a new "
                    "analysis"),
                {}};
        values.push_back({value, getOrCreateFreshLanes(value)});
    } else if (isa<XOp>(operation)) {
        AffineLaneTuple lanes;
        auto one = gf2::AffineExpr::one(environment);
        for (const auto &input : operands[0]) {
            auto expression = input->xorWith(one);
            assert(
                llvm::succeeded(expression) && "Operand scopes were validated");
            lanes.push_back(storage.intern(*expression));
        }
        values.push_back({operation->getResult(0), std::move(lanes)});
    } else {
        AffineLaneTuple targets;
        for (size_t lane = 0; lane < operands[0].size(); ++lane) {
            auto expression = operands[1][lane]->xorWith(*operands[0][lane]);
            assert(
                llvm::succeeded(expression) && "Operand scopes were validated");
            targets.push_back(storage.intern(*expression));
        }
        values.push_back({operation->getResult(0), operands[0]});
        values.push_back({operation->getResult(1), std::move(targets)});
    }
    return {
        {AffinePhaseCoverage::Supported,
         nullptr, "completed X/CNOT/H support transfer"},
        std::move(values)
    };
}

Operation* AffinePhaseAnalysis::getProducer(Value value) const
{
    auto root = circuit;
    if (!value || !isQubit(value.getType()) || !root
        || root->getNumRegions() != 1 || !root->getRegion(0).hasOneBlock())
        return nullptr;
    auto* block = &root->getRegion(0).front();
    if (auto argument = dyn_cast<BlockArgument>(value))
        return argument.getOwner() == block ? root.getOperation() : nullptr;
    auto* producer = value.getDefiningOp();
    return producer && producer->getBlock() == block ? producer : nullptr;
}

AffineCacheState AffinePhaseAnalysis::getCacheState(Value value) const
{
    auto* producer = getProducer(value);
    if (!producer) return AffineCacheState::NotRequested;
    if (circuitFailure) return AffineCacheState::Unsupported;
    auto found = cache.find(producer);
    return found == cache.end() ? AffineCacheState::NotRequested
                                : found->second.state;
}

void AffinePhaseAnalysis::clearCache()
{
    cache.clear();
    completed = false;
    circuitFailure.reset();
}

AffineLaneTransferResult
AffinePhaseAnalysis::failScheduling(AffinePhaseCoverageResult failure)
{
    // No earlier ready bundle is presented as a fact for a failed circuit.
    clearCache();
    retainedEvents.reset();
    statistics.phaseEvents = 0;
    statistics.phasePredicateReferences = 0;
    statistics.uniquePhasePredicates = 0;
    circuitFailure = std::move(failure);
    return {*circuitFailure, {}};
}

AffineLaneTransferResult
AffinePhaseAnalysis::executeProducer(Operation* operation)
{
    auto root = circuit;
    if (operation == root.getOperation()) return seedEntry();
    llvm::SmallVector<AffineLaneTuple> operands;
    for (Value value : operation->getOperands()) {
        if (!isa<QubitType>(value.getType())) continue;
        auto found = cache.find(getProducer(value));
        if (found == cache.end()
            || found->second.state != AffineCacheState::Ready)
            return {
                ineligible(operation, "quantum dependency is unresolved"),
                {}};
        auto state = llvm::find_if(
            found->second.values,
            [&](const auto &state) { return state.value == value; });
        if (state == found->second.values.end())
            return {
                ineligible(
                    operation,
                    "dependency did not publish the required quantum value"),
                {}};
        operands.push_back(state->lanes);
    }
    if (isa<XOp, CNOTOp, HOp>(operation))
        return transferGate(operation, operands);
    if (getAffinePhaseGateKind(operation)) {
        auto validation = validateLaneOperands(operation, operands);
        if (validation.coverage != AffinePhaseCoverage::Supported)
            return {validation, {}};
        return {
            {AffinePhaseCoverage::Supported,
             nullptr, "diagonal support forwarding"},
            {{operation->getResult(0), operands[0]}}
        };
    }
    return transferBookkeeping(operation, operands);
}

AffineLaneTransferResult AffinePhaseAnalysis::query(Value value)
{
    auto* requested = getProducer(value);
    auto root = circuit;
    if (!requested)
        return {
            ineligible(
                root,
                "query requires a quantum value from this circuit's entry "
                "block"),
            {}};
    if (circuitFailure) return {*circuitFailure, {}};
    if (getCacheState(value) == AffineCacheState::Ready) {
        ++statistics.cacheHits;
    } else {
        ++statistics.cacheMisses;
        llvm::SmallVector<Operation*> discover;
        llvm::SmallVector<Operation*> created;
        auto request = [&](Operation* operation) {
            if (cache.try_emplace(operation).second) {
                discover.push_back(operation);
                created.push_back(operation);
                statistics.peakCacheSize = std::max(
                    statistics.peakCacheSize,
                    static_cast<size_t>(cache.size()));
            }
        };
        request(requested);
        while (!discover.empty()) {
            auto* operation = discover.pop_back_val();
            if (operation != root.getOperation()) {
                auto support = checkOperation(operation);
                if (support.coverage != AffinePhaseCoverage::Supported)
                    return failScheduling(std::move(support));
            }
            llvm::SmallVector<Operation*> dependencies;
            llvm::DenseSet<Operation*> seen;
            if (operation != root.getOperation())
                for (Value operand : operation->getOperands()) {
                    if (!isa<QubitType>(operand.getType())) continue;
                    auto* producer = getProducer(operand);
                    if (!producer)
                        return failScheduling(ineligible(
                            operation,
                            "dependency is outside the supported circuit "
                            "boundary"));
                    if (!seen.insert(producer).second) continue;
                    dependencies.push_back(producer);
                    request(producer);
                    cache.find(producer)->second.dependents.push_back(
                        operation);
                }
            // Discovery can rehash the map. Reacquire entries after creating
            // dependencies instead of retaining invalidatable map references.
            cache.find(operation)->second.dependencies =
                std::move(dependencies);
        }

        std::deque<Operation*> ready;
        llvm::DenseSet<Operation*> queued;
        auto enqueue = [&](Operation* operation) {
            if (queued.insert(operation).second) {
                ready.push_back(operation);
                ++statistics.workItems;
            }
        };
        for (auto* operation : created) {
            auto &entry = cache.find(operation)->second;
            for (auto* dependency : entry.dependencies)
                if (cache.find(dependency)->second.state
                    != AffineCacheState::Ready)
                    ++entry.unresolved;
            if (!entry.unresolved) enqueue(operation);
        }
        while (!ready.empty()) {
            auto* operation = ready.front();
            ready.pop_front();
            ++statistics.visits;
            auto result = executeProducer(operation);
            if (result.status.coverage != AffinePhaseCoverage::Supported)
                return failScheduling(std::move(result.status));
            auto &entry = cache.find(operation)->second;
            entry.values = std::move(result.values);
            // Publish the complete bundle before making any sibling ready.
            entry.state = AffineCacheState::Ready;
            for (auto* user : entry.dependents) {
                auto &dependent = cache.find(user)->second;
                if (dependent.state != AffineCacheState::Pending) continue;
                assert(
                    dependent.unresolved && "Each dependency is notified once");
                if (--dependent.unresolved == 0) enqueue(user);
            }
        }
        if (getCacheState(value) != AffineCacheState::Ready)
            return failScheduling(ineligible(
                requested,
                "cyclic or unresolved quantum dependencies"));
    }
    const auto &values = cache.find(requested)->second.values;
    auto state = llvm::find_if(values, [&](const auto &state) {
        return state.value == value;
    });
    if (state == values.end())
        return failScheduling(ineligible(
            requested,
            "producer did not publish the requested quantum value"));
    return {
        {AffinePhaseCoverage::Supported, nullptr, "resolved quantum value"},
        {*state}
    };
}

AffinePhaseCoverageResult AffinePhaseAnalysis::analyzeOperations()
{
    if (circuitFailure) return *circuitFailure;
    if (completed)
        return {
            AffinePhaseCoverage::Supported,
            nullptr,
            "completed circuit analysis"};
    auto coverage = executionBoundary(circuit);
    if (coverage.coverage != AffinePhaseCoverage::Supported)
        return failScheduling(std::move(coverage)).status;
    auto resolve = [&](Value value) {
        return isQubit(value.getType()) ? query(value).status : coverage;
    };
    for (BlockArgument argument : circuit.getBody().front().getArguments()) {
        auto result = resolve(argument);
        if (result.coverage != AffinePhaseCoverage::Supported) return result;
    }
    for (Operation &operation : circuit.getBody().front()) {
        auto support = checkOperation(&operation);
        if (support.coverage != AffinePhaseCoverage::Supported)
            return failScheduling(std::move(support)).status;
        // Include sinks and operations with no quantum results: they can still
        // depend on unsupported producers and must not escape full analysis.
        for (Value operand : operation.getOperands()) {
            auto result = resolve(operand);
            if (result.coverage != AffinePhaseCoverage::Supported)
                return result;
        }
        for (Value value : operation.getResults()) {
            auto result = resolve(value);
            if (result.coverage != AffinePhaseCoverage::Supported)
                return result;
        }
    }
    completed = true;
    return {
        AffinePhaseCoverage::Supported,
        nullptr,
        "completed circuit analysis"};
}

AffinePhaseEventResult AffinePhaseAnalysis::collectPhaseEvents()
{
    if (circuitFailure) return {*circuitFailure, nullptr};
    auto coverage = analyzeOperations();
    if (coverage.coverage != AffinePhaseCoverage::Supported)
        return {std::move(coverage), nullptr};
    if (retainedEvents) return {coverage, retainedEvents};
    auto root = circuit;
    llvm::SmallVector<AffinePhaseEvent> events;
    size_t position = 0;
    for (Operation &operation : root.getBody().front()) {
        auto metadata = getAffinePhaseGateMetadata(&operation);
        if (metadata) {
            auto input = query(operation.getOperand(0));
            if (input.status.coverage != AffinePhaseCoverage::Supported)
                return {std::move(input.status), nullptr};
            assert(
                input.values.size() == 1
                && "A query returns its requested value only");
            events.push_back(
                {&operation,
                 std::move(*metadata),
                 std::move(input.values[0].lanes),
                 nullptr,
                 position});
        }
        ++position;
    }
    // All event dependencies are now resolved. The current straight-line
    // support model has independent entry/alloc/H coordinates; tuple
    // expressions encode their joint correlations. Freeze one top relation over
    // that basis, rather than copying a complete relation into each event.
    llvm::SmallVector<size_t> symbols;
    for (size_t symbol = 0; symbol < environment.getNumSymbols(); ++symbol)
        symbols.push_back(symbol);
    auto signature = gf2::RelationSignature::create(environment, symbols, {});
    assert(
        llvm::succeeded(signature)
        && "Fresh coordinates form a valid signature");
    auto context = std::make_shared<const AffinePhaseContext>(
        AffinePhaseContext{root, gf2::GF2AffineRelation::top(*signature)});
    llvm::DenseSet<const gf2::AffineExpr*> unique;
    size_t references = 0;
    for (auto &event : events) {
        event.context = context;
        references += event.predicates.size();
        for (const auto &predicate : event.predicates)
            unique.insert(predicate.get());
    }
    retainedEvents = std::make_shared<const AffinePhaseEventCollection>(
        AffinePhaseEventCollection{context, std::move(events)});
    statistics.phaseEvents = retainedEvents->events.size();
    statistics.phasePredicateReferences = references;
    statistics.uniquePhasePredicates = unique.size();
    return {coverage, retainedEvents};
}

AffinePhaseCoverageResult AffinePhaseAnalysis::analyze()
{ return collectPhaseEvents().status; }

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
    auto coverage = analyze();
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
        if (isQubit(argument.getType())) quantumValues.push_back(argument);
    }
    for (auto [index, operation] : llvm::enumerate(block))
        for (auto [resultIndex, value] :
             llvm::enumerate(operation.getResults())) {
            names.try_emplace(
                value,
                "%op" + std::to_string(index) + "."
                    + std::to_string(resultIndex));
            if (isQubit(value.getType())) quantumValues.push_back(value);
        }
    // Fresh coordinates are named by entry/alloc/H origin in IR order. The
    // coordinate numbers themselves may have been assigned in demand order.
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
    // Analysis already populated every complete tuple. Printing never queries
    // values, so enabling observations does not change cache counters.
    for (Value value : quantumValues) {
        const auto &bundle = cache.find(getProducer(value))->second.values;
        auto state = llvm::find_if(bundle, [&](const auto &state) {
            return state.value == value;
        });
        assert(
            state != bundle.end()
            && "Complete analysis populated each quantum value");
        stream << "  value " << names.lookup(value) << " (";
        if (auto* operation = value.getDefiningOp())
            stream << operation->getName();
        else
            stream << "entry";
        stream << ") = ";
        printPredicateTuple(stream, state->lanes, symbols);
        stream << "\n";
    }
    for (auto [index, event] : llvm::enumerate(retainedEvents->events)) {
        stream << "  event #" << index << " op" << event.position << " "
               << event.operation->getName()
               << " context=straight-line predicates=";
        printPredicateTuple(stream, event.predicates, symbols);
        if (const auto* rz = std::get_if<RzPhaseMetadata>(&event.metadata)) {
            stream << " theta=" << names.lookup(rz->theta);
            if (auto* producer = rz->theta.getDefiningOp())
                stream << " (" << producer->getName() << ")";
        } else if (
            const auto* native = std::get_if<TPhaseMetadata>(&event.metadata))
            stream << " adjoint=" << native->adjointOperationName;
        else if (
            const auto* native = std::get_if<TdgPhaseMetadata>(&event.metadata))
            stream << " adjoint=" << native->adjointOperationName;
        else
            stream << " native=S";
        stream << "\n";
    }
    stream << "  stats visits=" << statistics.visits
           << " work-items=" << statistics.workItems
           << " cache-hits=" << statistics.cacheHits
           << " cache-misses=" << statistics.cacheMisses
           << " peak-cache=" << statistics.peakCacheSize
           << " symbols=" << environment.getNumSymbols()
           << " expressions=" << storage.getStatistics().uniqueExpressions
           << " events=" << statistics.phaseEvents
           << " predicate-refs=" << statistics.phasePredicateReferences
           << " unique-predicates=" << statistics.uniquePhasePredicates << "\n";
}

} // namespace mlir::quantum

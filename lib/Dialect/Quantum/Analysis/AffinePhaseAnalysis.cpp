/// Implements circuit affine-phase analysis.
///
/// @file

#include "quantum-mlir/Dialect/Quantum/Analysis/AffinePhaseAnalysis.h"

#include "quantum-mlir/Dialect/Quantum/Analysis/AffinePhaseRegionInterfaces.h"
#include "quantum-mlir/Dialect/Quantum/Analysis/LinearUseAnalysis.h"
#include "quantum-mlir/Dialect/Quantum/IR/QuantumOps.h"

#include <algorithm>
#include <cassert>
#include <llvm/ADT/STLExtras.h>
#include <llvm/ADT/STLFunctionalExtras.h>
#include <llvm/ADT/TypeSwitch.h>
#include <mlir/Analysis/DataFlow/ConstantPropagationAnalysis.h>
#include <mlir/Analysis/DataFlow/DeadCodeAnalysis.h>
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

namespace {

/// Dispatches a primitive to its typed visitor overload.
template<typename Visitor>
auto dispatchPrimitive(Operation* operation, Visitor &&visitor)
{
    using Result = decltype(visitor.visit(operation));
    if (!operation) return visitor.visit(operation);
    return llvm::TypeSwitch<Operation*, Result>(operation)
        .template Case<
            AllocOp,
            SplitOp,
            MergeOp,
            DeallocateOp,
            qpu::ReturnOp,
            XOp,
            CNOTOp,
            SWAPOp,
            HOp,
            RzOp,
            TOp,
            TdgOp,
            SOp>([&](auto op) { return visitor.visit(op); })
        .Default([&](Operation* op) { return visitor.visit(op); });
}

struct PrimitiveSupport {
    template<typename Op>
    AffinePhaseCoverageResult visit(Op) const
    {
        return {
            AffinePhaseCoverage::Supported,
            nullptr,
            "supported quantum bookkeeping or gate"};
    }

    AffinePhaseCoverageResult visit(Operation* op) const
    {
        if (!op) return ineligible(nullptr, "missing operation");
        if (isa<qpu::CircuitOp, qpu::QPUModuleOp>(op))
            return deferred(
                op,
                "nested circuit ownership is analyzed separately");
        if (isa<GateOp, GateCallOp, ReturnOp, CallOpInterface>(op))
            return deferred(
                op,
                "gate definitions, calls, and returns require summary support");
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
};

/// Transfers checked lane tuples using supplied storage and freshness.
///
/// @pre Operand tuples match the operation's quantum operands and scope.
/// @post All result lanes are returned together.
struct LaneTransfer {
    using Values = llvm::SmallVector<AffineQuantumValueState>;
    using Result = llvm::FailureOr<Values>;

    const gf2::SymbolEnvironment &environment;
    AffinePhaseAnalysisStorage &storage;
    llvm::function_ref<AffineLaneTuple(Value)> freshLanes;
    llvm::ArrayRef<AffineLaneTuple> operands;

    Result fresh(Value value) const
    {
        return Values{
            {value, freshLanes(value)}
        };
    }

    Result forward(Value value) const
    {
        return Values{
            {value, operands.front()}
        };
    }

    Result visit(AllocOp op) const { return fresh(op.getResult()); }
    Result visit(HOp op) const { return fresh(op.getResult()); }

    Result visit(SplitOp op) const
    {
        Values values;
        size_t offset = 0;
        for (auto value : op.getResult()) {
            size_t width =
                static_cast<size_t>(cast<QubitType>(value.getType()).getSize());
            auto slice = llvm::ArrayRef<AffineExprRef>(operands.front())
                             .slice(offset, width);
            values.push_back(
                {value, AffineLaneTuple(slice.begin(), slice.end())});
            offset += width;
        }
        return values;
    }

    Result visit(MergeOp op) const
    {
        AffineLaneTuple lanes;
        for (const auto &operand : operands) llvm::append_range(lanes, operand);
        return Values{
            {op.getResult(), std::move(lanes)}
        };
    }

    Result visit(XOp op) const
    {
        AffineLaneTuple lanes;
        auto one = gf2::AffineExpr::one(environment);
        for (const auto &input : operands.front()) {
            auto expression = input->xorWith(one);
            assert(
                llvm::succeeded(expression) && "Operand scopes were validated");
            lanes.push_back(storage.intern(*expression));
        }
        return Values{
            {op.getResult(), std::move(lanes)}
        };
    }

    Result visit(CNOTOp op) const
    {
        AffineLaneTuple targets;
        for (size_t lane = 0; lane < operands[0].size(); ++lane) {
            auto expression = operands[1][lane]->xorWith(*operands[0][lane]);
            assert(
                llvm::succeeded(expression) && "Operand scopes were validated");
            targets.push_back(storage.intern(*expression));
        }
        return Values{
            {op.getControlOut(),        operands[0]},
            { op.getTargetOut(), std::move(targets)}
        };
    }

    Result visit(SWAPOp op) const
    {
        return Values{
            {op.getResultLhs(), operands[1]},
            {op.getResultRhs(), operands[0]}
        };
    }

    Result visit(RzOp op) const { return forward(op.getResult()); }
    Result visit(TOp op) const { return forward(op.getResult()); }
    Result visit(TdgOp op) const { return forward(op.getResult()); }
    Result visit(SOp op) const { return forward(op.getResult()); }
    Result visit(DeallocateOp) const { return Values{}; }
    Result visit(qpu::ReturnOp) const { return Values{}; }
    Result visit(Operation*) const { return llvm::failure(); }
};

} // namespace

/// Checks structural limits of the current transfer model.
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
    if (!operation || !root
        || operation->getParentOfType<qpu::CircuitOp>() != root)
        return ineligible(
            operation ? operation : root.getOperation(),
            "operation is outside this circuit");
    auto support = dispatchPrimitive(operation, PrimitiveSupport{});
    if (support.coverage != AffinePhaseCoverage::Supported) return support;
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

AffineLaneTransferResult AffinePhaseAnalysis::transferOperation(
    Operation* operation,
    llvm::ArrayRef<AffineLaneTuple> operands)
{
    auto support = checkOperation(operation);
    if (support.coverage != AffinePhaseCoverage::Supported)
        return {support, {}};
    auto validation = validateLaneOperands(operation, operands);
    if (validation.coverage != AffinePhaseCoverage::Supported)
        return {validation, {}};

    auto fresh = [&](Value value) { return getOrCreateFreshLanes(value); };
    LaneTransfer transfer{environment, storage, fresh, operands};
    auto values = dispatchPrimitive(operation, transfer);
    if (llvm::failed(values))
        return {
            ineligible(operation, "operation has no quantum lane transfer"),
            {}};
    return {
        {AffinePhaseCoverage::Supported,
         nullptr, "completed quantum lane transfer"},
        std::move(*values)
    };
}

AffineLaneTransferResult AffinePhaseAnalysis::transferBookkeeping(
    Operation* operation,
    llvm::ArrayRef<AffineLaneTuple> operands)
{
    if (!operation
        || !isa<AllocOp, SplitOp, MergeOp, DeallocateOp, qpu::ReturnOp>(
            operation))
        return {
            ineligible(
                operation,
                "operation is not handled by the bookkeeping helper"),
            {}};
    return transferOperation(operation, operands);
}

AffineLaneTransferResult AffinePhaseAnalysis::transferGate(
    Operation* operation,
    llvm::ArrayRef<AffineLaneTuple> operands)
{
    if (!operation || !isa<XOp, CNOTOp, SWAPOp, HOp>(operation))
        return {
            ineligible(
                operation,
                "operation is not handled by the X/CNOT/SWAP/H helper"),
            {}};
    return transferOperation(operation, operands);
}

namespace {

/// Atomic producer tuple under a shared joint relation.
class PhaseTupleState : public AnalysisState {
public:
    MLIR_DEFINE_EXPLICIT_INTERNAL_INLINE_TYPE_ID(PhaseTupleState)
    using AnalysisState::AnalysisState;

    const AffinePhaseValueBundle* getBundle() const { return bundle.get(); }

    llvm::FailureOr<ChangeResult> join(
        std::shared_ptr<const AffinePhaseValueBundle> incoming,
        ValueRange outputs)
    {
        if (!bundle) {
            bundle = std::move(incoming);
            return ChangeResult::Change;
        }
        // Bindings must be aligned before relations can be joined.
        if (bundle->getValues().size() != incoming->getValues().size())
            return llvm::failure();
        for (auto [left, right] :
             llvm::zip_equal(bundle->getValues(), incoming->getValues()))
            if (left.value != right.value || left.lanes != right.lanes)
                return llvm::failure();
        if (bundle->getContext() == incoming->getContext())
            return ChangeResult::NoChange;
        const auto &current = bundle->getContext()->relation;
        auto hull = current.join(incoming->getContext()->relation);
        if (llvm::failed(hull)) return llvm::failure();
        if (*hull == current) return ChangeResult::NoChange;
        auto snapshot = std::make_shared<const AffinePhaseRelationSnapshot>(
            AffinePhaseRelationSnapshot{
                std::move(*hull),
                bundle->getContext()->version + 1});
        auto joined = AffinePhaseValueBundle::create(
            std::move(snapshot),
            outputs,
            bundle->getValues());
        if (llvm::failed(joined)) return llvm::failure();
        bundle = std::move(*joined);
        return ChangeResult::Change;
    }

    void print(llvm::raw_ostream &stream) const override
    {
        if (!bundle) {
            stream << "uninitialized";
            return;
        }
        stream << "quantum tuple: " << bundle->getValues().size()
               << " values, context version " << bundle->getContext()->version;
    }

private:
    std::shared_ptr<const AffinePhaseValueBundle> bundle;
};

class IfInterfaceState : public AnalysisState {
public:
    MLIR_DEFINE_EXPLICIT_INTERNAL_INLINE_TYPE_ID(IfInterfaceState)
    using AnalysisState::AnalysisState;
    std::optional<AffinePhaseIfInterface> interface;
    void print(llvm::raw_ostream &stream) const override
    { stream << "conditional interface: " << bool(interface); }
};

} // namespace

/// Scoped tuple propagation; the dense base would recurse into deferred owners.
/// Producer tuples share history coordinates without copying the live SSA set.
class AffinePhaseDataFlow : public DataFlowAnalysis {
public:
    MLIR_DEFINE_EXPLICIT_INTERNAL_INLINE_TYPE_ID(AffinePhaseDataFlow)
    AffinePhaseDataFlow(DataFlowSolver &solver, AffinePhaseAnalysis &owner)
            : DataFlowAnalysis(solver),
              owner(owner)
    {}

    LogicalResult initialize(Operation* top) override
    {
        assert(top == owner.circuit.getOperation());
        auto entry = owner.seedEntry();
        if (entry.status.coverage != AffinePhaseCoverage::Supported)
            return owner.fail(std::move(entry.status));
        auto &block = owner.circuit.getBody().front();
        if (failed(registerBlock(block))) return failure();
        llvm::SmallVector<size_t> symbols;
        for (size_t i = 0; i < owner.environment.getNumSymbols(); ++i)
            symbols.push_back(i);
        auto signature =
            gf2::RelationSignature::create(owner.environment, symbols, {});
        if (llvm::failed(signature))
            return owner.fail(ineligible(top, "invalid circuit coordinates"));
        AffinePhaseRelationState support(*signature);
        auto joined = support.join(gf2::GF2AffineRelation::top(*signature));
        if (llvm::failed(joined))
            return owner.fail(ineligible(top, "invalid entry relation"));
        auto snapshot = support.publish();
        if (llvm::failed(snapshot))
            return owner.fail(ineligible(top, "missing entry relation"));
        context = *snapshot;
        if (failed(publish(
                getProgramPointBefore(&block),
                block.getArguments(),
                entry.values)))
            return failure();
        for (Operation &operation : block)
            if (failed(visit(getProgramPointAfter(&operation))))
                return failure();
        return success();
    }

    LogicalResult visit(ProgramPoint* point) override
    {
        if (owner.circuitFailure) return failure();
        if (point->isBlockStart()) return success();
        auto* operation = point->getPrevOp();
        if (isa<scf::IfOp>(operation)) {
            watchIf(point, cast<scf::IfOp>(operation));
            return success();
        }
        ++owner.statistics.visits;
        auto* live = getOrCreateFor<mlir::dataflow::Executable>(
            point,
            getProgramPointBefore(operation->getBlock()));
        if (!live->isLive()) return success();

        llvm::SmallVector<AffineLaneTuple> operands;
        for (Value value : operation->getOperands()) {
            if (!isa<QubitType>(value.getType())) continue;
            ProgramPoint* source;
            if (auto argument = dyn_cast<BlockArgument>(value)) {
                if (argument.getOwner() != operation->getBlock())
                    return owner.fail(
                        ineligible(operation, "foreign quantum operand"));
                source = getProgramPointBefore(argument.getOwner());
            } else {
                auto* producer = value.getDefiningOp();
                if (producer->getBlock() != operation->getBlock()
                    || !producer->isBeforeInBlock(operation))
                    return owner.fail(ineligible(
                        operation,
                        "invalid quantum SSA dependency"));
                source = getProgramPointAfter(producer);
            }
            auto* input =
                getOrCreateFor<PhaseTupleState>(point, source)->getBundle();
            if (!input) return success();
            auto* state = input->lookup(value);
            if (!state)
                return owner.fail(
                    ineligible(operation, "missing quantum tuple member"));
            operands.push_back(state->lanes);
        }
        bool quantum = isa<qpu::ReturnOp>(operation)
                       || llvm::any_of(operation->getResultTypes(), isQubit)
                       || !operands.empty();
        if (!quantum) return publish(point, operation->getResults(), {});
        auto result = owner.transferOperation(operation, operands);
        if (result.status.coverage != AffinePhaseCoverage::Supported)
            return owner.fail(std::move(result.status));
        return publish(point, operation->getResults(), result.values);
    }

private:
    void watchIf(ProgramPoint* point, scf::IfOp operation)
    {
        auto* state = getOrCreate<IfInterfaceState>(point);
        assert(
            state->interface && "Owned conditional interface was registered");
        getOrCreateFor<mlir::dataflow::Executable>(
            point,
            getProgramPointBefore(operation->getBlock()));
        for (const auto &arm : state->interface->getArms())
            getOrCreateFor<mlir::dataflow::Executable>(
                point,
                getProgramPointBefore(&arm.region->front()));
        for (Value input : state->interface->getInputs()) {
            if (!isa<QubitType>(input.getType())) {
                getOrCreateFor<
                    mlir::dataflow::Lattice<mlir::dataflow::ConstantValue>>(
                    point,
                    input);
                continue;
            }
            auto* source = isa<BlockArgument>(input)
                               ? getProgramPointBefore(
                                     cast<BlockArgument>(input).getOwner())
                               : getProgramPointAfter(input.getDefiningOp());
            getOrCreateFor<PhaseTupleState>(point, source);
        }
    }

    LogicalResult registerBlock(Block &block)
    {
        for (Operation &operation : block) {
            if (auto conditional = dyn_cast<scf::IfOp>(operation)) {
                for (Region &region : conditional->getRegions()) {
                    if (region.empty()) continue;
                    if (!region.hasOneBlock())
                        return owner.fail(deferred(
                            conditional,
                            "if interfaces require single-block regions"));
                    if (failed(registerBlock(region.front()))) return failure();
                }
                auto interface = AffinePhaseIfInterface::create(conditional);
                if (llvm::failed(interface))
                    return owner.fail(ineligible(
                        conditional,
                        "invalid conditional interface"));
                auto* point = getProgramPointAfter(&operation);
                getOrCreate<IfInterfaceState>(point)->interface =
                    std::move(*interface);
                watchIf(point, conditional);
                continue;
            }
            if (isa<scf::YieldOp>(operation)
                && isa<scf::IfOp>(operation.getParentOp()))
                continue;
            auto support = owner.checkOperation(&operation);
            if (support.coverage != AffinePhaseCoverage::Supported)
                return owner.fail(std::move(support));
            // Arm transfers await formal summaries; do not allocate caller
            // symbols.
            if (operation.getParentOp() != owner.circuit) continue;
            getOrCreate<PhaseTupleState>(getProgramPointAfter(&operation));
            if (isa<AllocOp, HOp>(operation))
                owner.getOrCreateFreshLanes(operation.getResult(0));
        }
        return success();
    }

    LogicalResult publish(
        ProgramPoint* point,
        ValueRange outputs,
        llvm::ArrayRef<AffineQuantumValueState> values)
    {
        auto bundle = AffinePhaseValueBundle::create(context, outputs, values);
        if (llvm::failed(bundle))
            return owner.fail(
                ineligible(owner.circuit, "invalid quantum tuple publication"));
        auto* state = getOrCreate<PhaseTupleState>(point);
        auto changed = state->join(std::move(*bundle), outputs);
        if (llvm::failed(changed))
            return owner.fail(ineligible(
                owner.circuit,
                "inconsistent straight-line tuple update"));
        if (*changed == ChangeResult::Change) ++owner.statistics.stateChanges;
        propagateIfChanged(state, *changed);
        return success();
    }

    AffinePhaseAnalysis &owner;
    AffinePhaseRelationSnapshotRef context;
};

AffinePhaseAnalysis::AffinePhaseAnalysis(qpu::CircuitOp circuit)
        : circuit(circuit)
{}

AffinePhaseAnalysis::~AffinePhaseAnalysis() = default;

LogicalResult AffinePhaseAnalysis::fail(AffinePhaseCoverageResult failure)
{
    if (!circuitFailure) circuitFailure = std::move(failure);
    return llvm::failure();
}

const AffinePhaseValueBundle*
AffinePhaseAnalysis::lookupBundle(Value value) const
{
    if (!solver || !value || !isQubit(value.getType()) || !circuit
        || !circuit->getRegion(0).hasOneBlock())
        return nullptr;
    auto* block = &circuit->getRegion(0).front();
    ProgramPoint* point;
    if (auto argument = dyn_cast<BlockArgument>(value)) {
        if (argument.getOwner() != block) return nullptr;
        point = solver->getProgramPointBefore(block);
    } else {
        auto* producer = value.getDefiningOp();
        if (producer->getBlock() != block) return nullptr;
        point = solver->getProgramPointAfter(producer);
    }
    auto* state = solver->lookupState<PhaseTupleState>(point);
    return state ? state->getBundle() : nullptr;
}

LogicalResult AffinePhaseAnalysis::analyze()
{
    if (completed) return success(!circuitFailure);
    completed = true;
    if (!circuit) return fail(ineligible(nullptr, "missing circuit root"));
    solver = std::make_unique<DataFlowSolver>(
        DataFlowConfig().setInterprocedural(false));
    // Scope validation must precede the framework analyses' recursive setup.
    solver->load<AffinePhaseDataFlow>(*this);
    solver->load<mlir::dataflow::DeadCodeAnalysis>();
    solver->load<mlir::dataflow::SparseConstantPropagation>();
    auto* ownership =
        solver->load<mlir::quantum::dataflow::LinearUseAnalysis>();
    if (failed(solver->initializeAndRun(circuit))) {
        if (!circuitFailure)
            return fail(ineligible(circuit, "dataflow solver failed"));
        return failure();
    }
    if (ownership->hasViolations())
        return fail(ineligible(
            ownership->getViolations().front()->getOwner(),
            "quantum operands must be uniquely consumed on each executable "
            "path"));
    auto &block = circuit.getBody().front();
    for (auto conditional : block.getOps<scf::IfOp>())
        return fail(deferred(
            conditional,
            "conditional summary execution is not implemented"));
    for (Operation &operation : block) {
        auto* state = solver->lookupState<PhaseTupleState>(
            solver->getProgramPointAfter(&operation));
        if (!state || !state->getBundle())
            return fail(
                ineligible(&operation, "unresolved quantum program point"));
    }
    return success();
}

AffineLaneTransferResult AffinePhaseAnalysis::query(Value value)
{
    if (failed(analyze())) return {*circuitFailure, {}};
    auto* bundle = lookupBundle(value);
    auto* state = bundle ? bundle->lookup(value) : nullptr;
    if (!state)
        return {
            ineligible(
                circuit,
                "query requires a quantum value from this circuit's entry "
                "block"),
            {}};
    ++statistics.lookups;
    return {
        {AffinePhaseCoverage::Supported, nullptr, "converged quantum value"},
        {*state}
    };
}

AffinePhaseCandidateResult AffinePhaseAnalysis::collectPhaseCandidates()
{
    if (failed(analyze())) return {*circuitFailure, {}};
    llvm::SmallVector<AffinePhaseCandidate> candidates;
    for (Operation &operation : circuit.getBody().front()) {
        if (!getAffinePhaseGateKind(&operation)) continue;
        auto value = operation.getOperand(0);
        const auto* bundle = lookupBundle(value);
        const auto* state = bundle->lookup(value);
        candidates.push_back(
            {&operation, state->lanes, bundle->getContext().get()});
    }
    return {
        {AffinePhaseCoverage::Supported, nullptr, "converged phase candidates"},
        std::move(candidates)
    };
}

} // namespace mlir::quantum

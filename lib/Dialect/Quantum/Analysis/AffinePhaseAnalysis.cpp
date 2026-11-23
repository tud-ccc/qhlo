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
    llvm::function_ref<LogicalResult(Operation*, std::string)> fail;

    template<typename Op>
    LogicalResult visit(Op) const
    { return success(); }

    LogicalResult visit(Operation* op) const
    {
        if (!op) return fail(nullptr, "missing operation");
        if (isa<qpu::CircuitOp, qpu::QPUModuleOp>(op))
            return fail(op, "nested circuit ownership is analyzed separately");
        if (isa<GateOp, GateCallOp, ReturnOp, CallOpInterface>(op))
            return fail(
                op,
                "gate definitions, calls, and returns require summary support");
        auto dialect = op->getName().getDialectNamespace();
        if (dialect == "quantum" || dialect == "qpu")
            return fail(
                op,
                "quantum primitive or effect is outside the eligible set");
        if (op->getNumRegions() || op->getNumSuccessors()
            || op->hasTrait<OpTrait::IsTerminator>())
            return fail(op, "region or CFG structure requires summary support");
        if (!llvm::all_of(op->getOperandTypes(), isClassicalScalar)
            || !llvm::all_of(op->getResultTypes(), isClassicalScalar))
            return fail(
                op,
                "classical operation has unsupported operand/result types");
        if (!isPure(op))
            return fail(
                op,
                "classical operation is not provably pure and speculatable");
        return success();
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

llvm::FailureOr<llvm::SmallVector<AffineQuantumValueState>>
AffinePhaseAnalysis::seedEntry()
{
    if (circuitFailure) return failure();
    if (!circuit) return fail(nullptr, "missing circuit root");
    if (!circuit.getBody().hasOneBlock())
        return fail(circuit, "execution requires a single straight-line block");
    auto type = circuit.getFunctionType();
    if (!llvm::all_of(type.getInputs(), isBoundaryType)
        || !llvm::all_of(type.getResults(), isBoundaryType))
        return fail(circuit, "unsupported circuit boundary types");
    llvm::SmallVector<AffineQuantumValueState> values;
    for (BlockArgument argument : circuit.getBody().front().getArguments())
        if (isa<QubitType>(argument.getType()))
            values.push_back({argument, getOrCreateFreshLanes(argument)});
    return values;
}

LogicalResult AffinePhaseAnalysis::checkOperation(Operation* operation)
{
    if (!operation || !circuit
        || operation->getParentOfType<qpu::CircuitOp>() != circuit)
        return fail(
            operation ? operation : circuit.getOperation(),
            "operation is outside this circuit");
    auto reportFailure = [&](Operation* op, std::string reason) {
        return fail(op, std::move(reason));
    };
    return dispatchPrimitive(operation, PrimitiveSupport{reportFailure});
}

LogicalResult AffinePhaseAnalysis::validateLaneOperands(
    Operation* operation,
    llvm::ArrayRef<AffineLaneTuple> operands)
{
    size_t index = 0;
    for (Value operand : operation->getOperands()) {
        if (!isa<QubitType>(operand.getType())) continue;
        if (index >= operands.size()
            || operands[index].size()
                   != static_cast<size_t>(
                       cast<QubitType>(operand.getType()).getSize()))
            return fail(
                operation,
                "quantum operand tuple arity or lane width is invalid");
        for (const auto &lane : operands[index])
            if (!lane || !(lane->getEnvironment() == environment))
                return fail(
                    operation,
                    "lane handle is null or belongs to an incompatible scope");
        ++index;
    }
    if (index != operands.size())
        return fail(operation, "too many quantum operand tuples");
    return success();
}

llvm::FailureOr<llvm::SmallVector<AffineQuantumValueState>>
AffinePhaseAnalysis::transferOperation(
    Operation* operation,
    llvm::ArrayRef<AffineLaneTuple> operands)
{
    if (circuitFailure) return failure();
    if (failed(checkOperation(operation))
        || failed(validateLaneOperands(operation, operands)))
        return failure();
    auto fresh = [&](Value value) { return getOrCreateFreshLanes(value); };
    auto values = dispatchPrimitive(
        operation,
        LaneTransfer{environment, storage, fresh, operands});
    if (llvm::failed(values))
        return fail(operation, "operation has no quantum lane transfer");
    return values;
}

llvm::FailureOr<llvm::SmallVector<AffineQuantumValueState>>
AffinePhaseAnalysis::transferBookkeeping(
    Operation* operation,
    llvm::ArrayRef<AffineLaneTuple> operands)
{
    if (!operation
        || !isa<AllocOp, SplitOp, MergeOp, DeallocateOp, qpu::ReturnOp>(
            operation))
        return fail(
            operation,
            "operation is not handled by the bookkeeping helper");
    return transferOperation(operation, operands);
}

llvm::FailureOr<llvm::SmallVector<AffineQuantumValueState>>
AffinePhaseAnalysis::transferGate(
    Operation* operation,
    llvm::ArrayRef<AffineLaneTuple> operands)
{
    if (!operation || !isa<XOp, CNOTOp, SWAPOp, HOp>(operation))
        return fail(
            operation,
            "operation is not handled by the X/CNOT/SWAP/H helper");
    return transferOperation(operation, operands);
}

namespace {

/// Formal coordinates for one lexical block.
class PhaseScopeState : public AnalysisState {
public:
    MLIR_DEFINE_EXPLICIT_INTERNAL_INLINE_TYPE_ID(PhaseScopeState)
    using AnalysisState::AnalysisState;
    gf2::SymbolEnvironment environment;
    llvm::SmallVector<Value> inputs;
    llvm::DenseMap<Value, AffineLaneTuple> origins;
    std::optional<gf2::RelationSignature> signature;
    void print(llvm::raw_ostream &stream) const override
    { stream << "scope: " << environment.getNumSymbols() << " coordinates"; }
};

class IfInterfaceState : public AnalysisState {
public:
    MLIR_DEFINE_EXPLICIT_INTERNAL_INLINE_TYPE_ID(IfInterfaceState)
    using AnalysisState::AnalysisState;
    std::optional<AffinePhaseIfInterface> interface;
    std::optional<gf2::RelationSignature> signature;
    void print(llvm::raw_ostream &stream) const override
    { stream << "conditional interface: " << bool(interface); }
};

/// Renames a projected interface, preserving its coordinate order.
static llvm::FailureOr<gf2::GF2AffineRelation> renameInterface(
    const gf2::GF2AffineRelation &relation,
    const gf2::RelationSignature &signature)
{
    auto generators = relation.toGenerators();
    if (generators.isBottom()) return gf2::GF2AffineRelation::bottom(signature);
    auto renamed = gf2::AffineGeneratorForm::create(
        signature,
        *generators.getBasePoint(),
        generators.getDirections());
    if (llvm::failed(renamed)) return llvm::failure();
    return gf2::GF2AffineRelation::fromGenerators(*renamed);
}

/// Computes R(X,Y) by jointly eliminating the block's internal coordinates.
static llvm::FailureOr<gf2::GF2AffineRelation> summarizeArm(
    const gf2::GF2AffineRelation &context,
    llvm::ArrayRef<AffineExprRef> inputs,
    llvm::ArrayRef<AffineExprRef> outputs,
    const gf2::RelationSignature &signature)
{
    gf2::SymbolEnvironment temporary;
    llvm::SmallVector<size_t> symbols;
    for (size_t i = 0;
         i < context.getSignature().getEnvironment().getNumSymbols();
         ++i)
        symbols.push_back(temporary.addSymbol());
    auto mapping = symbols;
    llvm::SmallVector<size_t> interface;
    llvm::SmallVector<gf2::AffineExpr> equations;
    for (const auto &equation : context.getConstraints()) {
        auto translated = equation.translate(temporary, mapping);
        if (llvm::failed(translated)) return llvm::failure();
        equations.push_back(*translated);
    }
    for (const auto &predicate :
         llvm::concat<const AffineExprRef>(inputs, outputs)) {
        auto translated = predicate->translate(temporary, mapping);
        if (llvm::failed(translated)) return llvm::failure();
        size_t symbol = temporary.addSymbol();
        interface.push_back(symbol);
        symbols.push_back(symbol);
        auto variable = gf2::AffineExpr::variable(temporary, symbol);
        equations.push_back(*translated->xorWith(*variable));
    }
    auto all = gf2::RelationSignature::create(temporary, symbols, {});
    auto relation = gf2::GF2AffineRelation::fromEquations(*all, equations);
    if (llvm::failed(relation)) return llvm::failure();
    auto projected = relation->project(interface, {});
    if (llvm::failed(projected)) return llvm::failure();
    return renameInterface(*projected, signature);
}

} // namespace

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
        if (failed(entry)) return failure();
        auto &block = owner.circuit.getBody().front();
        if (failed(registerBlock(block))) return failure();
        if (failed(initializeScope(block, block.getArguments(), true)))
            return failure();
        return visitBlock(block);
    }

    LogicalResult visit(ProgramPoint* point) override
    {
        if (owner.circuitFailure) return failure();
        if (point->isBlockStart()) return success();
        auto* operation = point->getPrevOp();
        ++owner.statistics.visits;
        auto &block = *operation->getBlock();
        auto* scope =
            getOrCreate<PhaseScopeState>(getProgramPointBefore(&block));
        auto* before = getOrCreateFor<PhaseTupleState>(
            point,
            getProgramPointBefore(operation));
        if (!before->isInitialized()) return success();
        if (auto conditional = dyn_cast<scf::IfOp>(operation))
            return transferIf(point, conditional, *scope, before->getContext());

        llvm::SmallVector<AffineLaneTuple> operands;
        for (Value value : operation->getOperands()) {
            if (!isQubit(value.getType())) continue;
            auto* input = operandTuple(point, block, value);
            if (!input) return success();
            auto* member = input->lookup(value);
            if (!member)
                return owner.fail(operation, "missing quantum tuple member");
            operands.push_back(member->lanes);
        }
        if (isa<scf::YieldOp>(operation)) {
            if (failed(publishSummary(
                    point,
                    block,
                    operands,
                    before->getContext())))
                return failure();
            return publish(point, {}, {}, before->getContext());
        }
        bool quantum = isa<qpu::ReturnOp>(operation)
                       || llvm::any_of(operation->getResultTypes(), isQubit)
                       || !operands.empty();
        if (!quantum)
            return publish(
                point,
                operation->getResults(),
                {},
                before->getContext());
        auto fresh = [&](Value value) { return scope->origins.lookup(value); };
        auto values = dispatchPrimitive(
            operation,
            LaneTransfer{scope->environment, owner.storage, fresh, operands});
        if (llvm::failed(values))
            return owner.fail(
                operation,
                "operation has no quantum lane transfer");
        return publish(
            point,
            operation->getResults(),
            *values,
            before->getContext());
    }

private:
    const PhaseTupleState*
    operandTuple(ProgramPoint* dependent, Block &block, Value value)
    {
        auto* source = value.getParentBlock() == &block
                           ? (isa<BlockArgument>(value)
                                  ? getProgramPointBefore(&block)
                                  : getProgramPointAfter(value.getDefiningOp()))
                           : getProgramPointBefore(&block);
        auto* state = getOrCreateFor<PhaseTupleState>(dependent, source);
        return state->isInitialized() ? state : nullptr;
    }

    LogicalResult registerBlock(Block &block)
    {
        for (Operation &operation : block) {
            getOrCreate<PhaseTupleState>(getProgramPointAfter(&operation));
            if (auto conditional = dyn_cast<scf::IfOp>(operation)) {
                for (Region &region : conditional->getRegions()) {
                    if (region.empty()) continue;
                    if (!region.hasOneBlock())
                        return owner.fail(
                            conditional,
                            "if interfaces require single-block regions");
                    if (failed(registerBlock(region.front()))) return failure();
                }
                auto interface = AffinePhaseIfInterface::create(conditional);
                if (llvm::failed(interface))
                    return owner.fail(
                        conditional,
                        "invalid conditional interface");
                auto* state = getOrCreate<IfInterfaceState>(
                    getProgramPointAfter(&operation));
                state->interface = std::move(*interface);
                continue;
            }
            if (isa<scf::YieldOp>(operation)
                && isa<scf::IfOp>(operation.getParentOp()))
                continue;
            if (failed(owner.checkOperation(&operation))) return failure();
        }
        return success();
    }

    LogicalResult
    initializeScope(Block &block, ValueRange inputs, bool root = false)
    {
        auto* start = getProgramPointBefore(&block);
        auto* scope = getOrCreate<PhaseScopeState>(start);
        if (root) scope->environment = owner.environment;
        scope->inputs.assign(inputs.begin(), inputs.end());
        auto fresh = [&](Value value) {
            if (!isQubit(value.getType())) return;
            AffineLaneTuple lanes;
            if (root)
                lanes = owner.getOrCreateFreshLanes(value);
            else
                for (int64_t i = 0;
                     i < cast<QubitType>(value.getType()).getSize();
                     ++i) {
                    auto symbol = scope->environment.addSymbol();
                    lanes.push_back(
                        owner.storage.intern(*gf2::AffineExpr::variable(
                            scope->environment,
                            symbol)));
                }
            scope->origins.try_emplace(value, std::move(lanes));
        };
        for (Value input : inputs) fresh(input);
        for (Operation &operation : block)
            if (isa<AllocOp, HOp, scf::IfOp>(operation))
                for (Value value : operation.getResults()) fresh(value);
        llvm::SmallVector<size_t> symbols;
        for (size_t i = 0; i < scope->environment.getNumSymbols(); ++i)
            symbols.push_back(i);
        scope->signature =
            *gf2::RelationSignature::create(scope->environment, symbols, {});
        auto context = std::make_shared<const gf2::GF2AffineRelation>(
            gf2::GF2AffineRelation::top(*scope->signature));
        llvm::SmallVector<AffineQuantumValueState> values;
        for (Value input : inputs)
            if (isQubit(input.getType()))
                values.push_back({input, scope->origins.lookup(input)});
        if (failed(publish(start, inputs, values, context))) return failure();
        for (auto conditional : block.getOps<scf::IfOp>()) {
            auto* state = getOrCreate<IfInterfaceState>(
                getProgramPointAfter(conditional));
            gf2::SymbolEnvironment formal;
            llvm::SmallVector<size_t> in, out;
            auto append = [&](ValueRange ports,
                              llvm::SmallVectorImpl<size_t> &coordinates) {
                for (Value value : ports)
                    if (isQubit(value.getType()))
                        for (int64_t i = 0;
                             i < cast<QubitType>(value.getType()).getSize();
                             ++i)
                            coordinates.push_back(formal.addSymbol());
            };
            append(state->interface->getCaptures(), in);
            append(conditional.getResults(), out);
            state->signature = *gf2::RelationSignature::create(formal, in, out);
            for (const auto &arm : state->interface->getArms()) {
                auto &body = arm.region->front();
                if (failed(
                        initializeScope(body, state->interface->getCaptures())))
                    return failure();
            }
        }
        return success();
    }

    LogicalResult visitBlock(Block &block)
    {
        for (Operation &operation : block) {
            if (auto conditional = dyn_cast<scf::IfOp>(operation))
                for (Region &region : conditional->getRegions())
                    if (!region.empty() && failed(visitBlock(region.front())))
                        return failure();
            if (failed(visit(getProgramPointAfter(&operation))))
                return failure();
        }
        return success();
    }

    LogicalResult publishSummary(
        ProgramPoint* point,
        Block &block,
        llvm::ArrayRef<AffineLaneTuple> operands,
        AffinePhaseRelationRef context)
    {
        auto* scope =
            getOrCreate<PhaseScopeState>(getProgramPointBefore(&block));
        auto* interface = getOrCreate<IfInterfaceState>(
            getProgramPointAfter(block.getParentOp()));
        AffineLaneTuple inputs, outputs;
        for (Value input : scope->inputs)
            if (isQubit(input.getType()))
                llvm::append_range(inputs, scope->origins.lookup(input));
        for (const auto &tuple : operands) llvm::append_range(outputs, tuple);
        auto relation =
            summarizeArm(*context, inputs, outputs, *interface->signature);
        if (llvm::failed(relation))
            return owner.fail(block.getParentOp(), "invalid arm summary");
        auto* state = getOrCreate<ArmSummaryState>(point);
        auto changed = state->join(*relation);
        if (llvm::failed(changed)) return failure();
        propagateIfChanged(state, *changed);
        return success();
    }

    LogicalResult transferIf(
        ProgramPoint* point,
        scf::IfOp operation,
        PhaseScopeState &scope,
        AffinePhaseRelationRef context)
    {
        auto* state = getOrCreate<IfInterfaceState>(point);
        std::optional<bool> condition;
        // Caller constants select applications, never reusable arm summaries.
        if (operation->getParentOp() == owner.circuit) {
            auto* lattice = getOrCreateFor<
                mlir::dataflow::Lattice<mlir::dataflow::ConstantValue>>(
                point,
                operation.getCondition());
            if (lattice->getValue().isUninitialized()) return success();
            if (auto value = dyn_cast_or_null<IntegerAttr>(
                    lattice->getValue().getConstantValue()))
                condition = !value.getValue().isZero();
        }
        auto joined = gf2::GF2AffineRelation::bottom(*state->signature);
        for (const auto &arm : state->interface->getArms()) {
            bool thenArm = arm.region == &operation.getThenRegion();
            if (condition && *condition != thenArm) continue;
            if (operation->getParentOp() == owner.circuit) {
                auto* executable = getOrCreateFor<mlir::dataflow::Executable>(
                    point,
                    getProgramPointBefore(&arm.region->front()));
                if (!executable->isLive()) return success();
            }
            auto* summary = getOrCreateFor<ArmSummaryState>(
                point,
                getProgramPointAfter(arm.region->front().getTerminator()));
            if (!summary->getRelation()) return success();
            auto hull = joined.join(*summary->getRelation());
            if (llvm::failed(hull)) return failure();
            joined = std::move(*hull);
        }
        if (state->interface->getParentEdge() && (!condition || !*condition)) {
            auto hull =
                joined.join(gf2::GF2AffineRelation::top(*state->signature));
            if (llvm::failed(hull)) return failure();
            joined = std::move(*hull);
        }
        llvm::SmallVector<gf2::AffineExpr> incoming;
        for (Value capture : state->interface->getCaptures()) {
            if (!isQubit(capture.getType())) continue;
            auto* bundle = operandTuple(point, *operation->getBlock(), capture);
            if (!bundle) return success();
            auto* value = bundle->lookup(capture);
            if (!value)
                return owner.fail(operation, "missing conditional capture");
            for (const auto &lane : value->lanes) incoming.push_back(*lane);
        }
        llvm::SmallVector<AffineQuantumValueState> values;
        llvm::SmallVector<size_t> outputs, retained;
        for (Value result : operation.getResults()) {
            if (!isQubit(result.getType())) continue;
            auto lanes = scope.origins.lookup(result);
            for (const auto &lane : lanes)
                for (size_t symbol : scope.signature->getSymbols())
                    if (*lane->getCoefficient(symbol))
                        outputs.push_back(symbol);
            values.push_back({result, std::move(lanes)});
        }
        for (size_t symbol : scope.signature->getSymbols())
            if (!llvm::is_contained(outputs, symbol))
                retained.push_back(symbol);
        // Keep all history; only these unused result coordinates are fresh.
        auto caller = context->project(retained, {});
        auto signature = gf2::RelationSignature::create(
            scope.environment,
            retained,
            outputs);
        if (llvm::failed(caller) || llvm::failed(signature)) return failure();
        auto application = joined.apply(incoming, *caller, *signature);
        if (llvm::failed(application))
            return owner.fail(operation, "invalid conditional application");
        auto relation = gf2::GF2AffineRelation::fromEquations(
            *scope.signature,
            application->relation.getConstraints());
        if (llvm::failed(relation)) return failure();
        auto contextAfter = std::make_shared<const gf2::GF2AffineRelation>(
            std::move(*relation));
        return publish(
            point,
            operation.getResults(),
            values,
            std::move(contextAfter));
    }

    LogicalResult publish(
        ProgramPoint* point,
        ValueRange outputs,
        llvm::ArrayRef<AffineQuantumValueState> values,
        AffinePhaseRelationRef context)
    {
        auto* state = getOrCreate<PhaseTupleState>(point);
        auto changed = state->join(std::move(context), outputs, values);
        if (llvm::failed(changed))
            return owner.fail(
                owner.circuit,
                "inconsistent quantum tuple update");
        if (*changed == ChangeResult::Change) ++owner.statistics.stateChanges;
        propagateIfChanged(state, *changed);
        return success();
    }

    AffinePhaseAnalysis &owner;
};

AffinePhaseAnalysis::AffinePhaseAnalysis(qpu::CircuitOp circuit)
        : circuit(circuit)
{}

AffinePhaseAnalysis::~AffinePhaseAnalysis() = default;

LogicalResult
AffinePhaseAnalysis::fail(Operation* operation, std::string reason)
{
    if (!circuitFailure)
        circuitFailure = AffinePhaseFailure{operation, std::move(reason)};
    return llvm::failure();
}

const PhaseTupleState* AffinePhaseAnalysis::lookupTuple(Value value) const
{
    if (!solver || !value || !isQubit(value.getType()) || !circuit
        || !circuit->getRegion(0).hasOneBlock())
        return nullptr;
    auto* block = value.getParentBlock();
    auto* parent = block ? block->getParentOp() : nullptr;
    if (!parent
        || (parent != circuit
            && parent->getParentOfType<qpu::CircuitOp>() != circuit))
        return nullptr;
    auto* point = isa<BlockArgument>(value)
                      ? solver->getProgramPointBefore(block)
                      : solver->getProgramPointAfter(value.getDefiningOp());
    auto* state = solver->lookupState<PhaseTupleState>(point);
    return state && state->isInitialized() ? state : nullptr;
}

LogicalResult AffinePhaseAnalysis::analyze()
{
    if (completed || circuitFailure) return success(!circuitFailure);
    completed = true;
    if (!circuit) return fail(nullptr, "missing circuit root");
    solver = std::make_unique<DataFlowSolver>(
        DataFlowConfig().setInterprocedural(false));
    // Scope validation must precede the framework analyses' recursive setup.
    solver->load<AffinePhaseDataFlow>(*this);
    solver->load<mlir::dataflow::DeadCodeAnalysis>();
    solver->load<mlir::dataflow::SparseConstantPropagation>();
    auto* ownership =
        solver->load<mlir::quantum::dataflow::LinearUseAnalysis>();
    if (failed(solver->initializeAndRun(circuit))) {
        if (!circuitFailure) return fail(circuit, "dataflow solver failed");
        return failure();
    }
    if (ownership->hasViolations())
        return fail(
            ownership->getViolations().front()->getOwner(),
            "quantum operands must be uniquely consumed on each executable "
            "path");
    auto unresolved = circuit.walk([&](Operation* operation) {
        if (operation == circuit.getOperation()) return WalkResult::advance();
        auto* state = solver->lookupState<PhaseTupleState>(
            solver->getProgramPointAfter(operation));
        if (!state || !state->isInitialized()) {
            (void)fail(operation, "unresolved quantum program point");
            return WalkResult::interrupt();
        }
        return WalkResult::advance();
    });
    if (unresolved.wasInterrupted()) return failure();
    return success();
}

llvm::FailureOr<llvm::SmallVector<AffineQuantumValueState>>
AffinePhaseAnalysis::query(Value value)
{
    if (failed(analyze())) return failure();
    auto* tuple = lookupTuple(value);
    auto* state = tuple ? tuple->lookup(value) : nullptr;
    if (!state)
        return fail(
            circuit,
            "query requires a quantum value from this circuit");
    ++statistics.lookups;
    return llvm::SmallVector<AffineQuantumValueState>{*state};
}

llvm::FailureOr<llvm::SmallVector<AffinePhaseCandidate>>
AffinePhaseAnalysis::collectPhaseCandidates()
{
    if (failed(analyze())) return failure();
    llvm::SmallVector<AffinePhaseCandidate> candidates;
    circuit.walk<WalkOrder::PreOrder>([&](Operation* operation) {
        if (!isa<RzOp, TOp, TdgOp, SOp>(operation)) return;
        auto* block = operation->getBlock();
        auto* live = solver->lookupState<mlir::dataflow::Executable>(
            solver->getProgramPointBefore(block));
        if (!live || !live->isLive()) return;
        auto value = operation->getOperand(0);
        auto* input = value.getParentBlock() == block
                          ? lookupTuple(value)
                          : solver->lookupState<PhaseTupleState>(
                                solver->getProgramPointBefore(block));
        auto* final = solver->lookupState<PhaseTupleState>(
            solver->getProgramPointAfter(block->getTerminator()));
        AffineLaneTuple predicates;
        for (const auto &lane : input->lookup(value)->lanes) {
            auto normalized = final->getContext()->normalize(*lane);
            assert(llvm::succeeded(normalized) && normalized->has_value());
            predicates.push_back(storage.intern(**normalized));
        }
        candidates.push_back(
            {operation, std::move(predicates), final->getContext().get()});
    });
    return candidates;
}

} // namespace mlir::quantum

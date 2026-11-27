/// Implements circuit affine-phase analysis.
///
/// @file

#include "quantum-mlir/Dialect/Quantum/Analysis/AffinePhaseAnalysis.h"

#include "quantum-mlir/Dialect/Quantum/Analysis/LinearUseAnalysis.h"
#include "quantum-mlir/Dialect/Quantum/IR/QuantumOps.h"
#include "quantum-mlir/Dialect/Quantum/Interfaces/InferAffineSupportInterface.h"

#include <algorithm>
#include <cassert>
#include <llvm/ADT/STLExtras.h>
#include <llvm/ADT/SetVector.h>
#include <mlir/Analysis/DataFlow/ConstantPropagationAnalysis.h>
#include <mlir/Analysis/DataFlow/DeadCodeAnalysis.h>
#include <mlir/Dialect/SCF/IR/SCF.h>
#include <mlir/Interfaces/CallInterfaces.h>
#include <mlir/Interfaces/SideEffectInterfaces.h>
#include <mlir/Transforms/RegionUtils.h>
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

/// Fresh declarations use full result indices, including classical ports.
static llvm::FailureOr<llvm::SmallVector<unsigned>>
freshResultIndices(Operation* op)
{
    llvm::SmallVector<unsigned> indices;
    if (isa<scf::IfOp>(op)) {
        for (auto [index, value] : llvm::enumerate(op->getResults()))
            if (isQubit(value.getType())) indices.push_back(index);
    } else if (auto interface = dyn_cast<InferAffineSupportInterface>(op))
        indices = interface.getFreshQuantumResultIndices();
    for (auto [index, result] : llvm::enumerate(indices))
        if (result >= op->getNumResults()
            || !isQubit(op->getResult(result).getType())
            || (index && indices[index - 1] >= result))
            return llvm::failure();
    return indices;
}

AffineLaneTuple AffinePhaseAnalysis::freshLanes(
    const AffinePhaseLattice &state,
    gf2::SymbolEnvironment &scope,
    Value value)
{
    for (const auto &binding : state.getBindings())
        if (binding.value == value) return binding.lanes;
    AffineLaneTuple lanes;
    for (int64_t lane = 0; lane < cast<QubitType>(value.getType()).getSize();
         ++lane) {
        auto expression = gf2::AffineExpr::variable(scope, scope.addSymbol());
        assert(llvm::succeeded(expression));
        lanes.push_back(storage.intern(*expression));
    }
    return lanes;
}

LogicalResult AffinePhaseAnalysis::prepareBlock(
    Block &block,
    ValueRange inputs,
    gf2::SymbolEnvironment &scope)
{
    auto* entry = solver->getOrCreateState<AffinePhaseLattice>(
        solver->getProgramPointBefore(&block));
    if (entry->isInitialized()) return success();
    llvm::SmallVector<AffineQuantumValueState> values;
    for (Value input : inputs)
        if (isQubit(input.getType()))
            values.push_back({input, freshLanes(*entry, scope, input)});
    entry->prepareBindings(values);
    for (Operation &op : block) {
        auto indices = freshResultIndices(&op);
        if (llvm::failed(indices))
            return fail(&op, "invalid affine fresh-result declaration");
        if (indices->empty()) continue;
        auto* state = solver->getOrCreateState<AffinePhaseLattice>(
            solver->getProgramPointAfter(&op));
        if (!state->getBindings().empty()) continue;
        llvm::SmallVector<AffineQuantumValueState> origins;
        for (unsigned index : *indices) {
            Value result = op.getResult(index);
            origins.push_back({result, freshLanes(*state, scope, result)});
        }
        state->prepareBindings(origins);
    }
    llvm::SmallVector<size_t> symbols;
    for (size_t i = 0; i < scope.getNumSymbols(); ++i) symbols.push_back(i);
    auto signature = gf2::RelationSignature::create(scope, symbols, {});
    assert(llvm::succeeded(signature));
    auto changed = entry->join(
        std::make_shared<const gf2::GF2AffineRelation>(
            gf2::GF2AffineRelation::top(*signature)),
        inputs,
        values);
    if (llvm::failed(changed))
        return fail(block.getParentOp(), "invalid formal entry");
    solver->propagateIfChanged(entry, *changed);
    return success();
}

AffineLaneTuple AffinePhaseAnalysis::getPreparedLanes(Value value)
{
    auto* state = solver->lookupState<AffinePhaseLattice>(
        solver->getProgramPointAfter(value.getDefiningOp()));
    assert(state && "Producer origins were prepared");
    for (const auto &binding : state->getBindings())
        if (binding.value == value) return binding.lanes;
    llvm_unreachable("Missing prepared origin");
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
    if (!solver)
        solver = std::make_unique<DataFlowSolver>(
            DataFlowConfig().setInterprocedural(false));
    auto &block = circuit.getBody().front();
    if (failed(prepareBlock(block, block.getArguments(), environment)))
        return failure();
    const auto* entry = solver->lookupState<AffinePhaseLattice>(
        solver->getProgramPointBefore(&block));
    return llvm::SmallVector<AffineQuantumValueState>(entry->getBindings());
}

LogicalResult AffinePhaseAnalysis::checkOperation(Operation* operation)
{
    if (!operation || !circuit
        || operation->getParentOfType<qpu::CircuitOp>() != circuit)
        return fail(
            operation ? operation : circuit.getOperation(),
            "operation is outside this circuit");
    if (isa<qpu::ReturnOp>(operation)) return success();
    // Support inference alone does not establish phase/effect eligibility.
    if (isa<AllocOp,
            SplitOp,
            MergeOp,
            DeallocateOp,
            XOp,
            CNOTOp,
            SWAPOp,
            HOp,
            RzOp,
            TOp,
            TdgOp,
            SOp>(operation)) {
        if (!isa<InferAffineSupportInterface>(operation))
            return fail(
                operation,
                "eligible primitive has no affine support interface");
        return success();
    }
    if (isa<qpu::CircuitOp, qpu::QPUModuleOp>(operation))
        return fail(
            operation,
            "nested circuit ownership is analyzed separately");
    if (isa<GateOp, GateCallOp, ReturnOp, CallOpInterface>(operation))
        return fail(
            operation,
            "gate definitions, calls, and returns require summary support");
    auto dialect = operation->getName().getDialectNamespace();
    if (dialect == "quantum" || dialect == "qpu")
        return fail(
            operation,
            "quantum primitive or effect is outside the eligible set");
    if (operation->getNumRegions() || operation->getNumSuccessors()
        || operation->hasTrait<OpTrait::IsTerminator>())
        return fail(
            operation,
            "region or CFG structure requires summary support");
    if (!llvm::all_of(operation->getOperandTypes(), isClassicalScalar)
        || !llvm::all_of(operation->getResultTypes(), isClassicalScalar))
        return fail(
            operation,
            "classical operation has unsupported operand/result types");
    if (!isPure(operation))
        return fail(
            operation,
            "classical operation is not provably pure and speculatable");
    return success();
}

llvm::FailureOr<llvm::SmallVector<AffineQuantumValueState>>
AffinePhaseAnalysis::inferPrimitiveSupport(
    Operation* operation,
    const gf2::SymbolEnvironment &scope,
    llvm::ArrayRef<AffineLaneTuple> operands)
{
    if (!llvm::all_of(operation->getOperandTypes(), isBoundaryType)
        || !llvm::all_of(operation->getResultTypes(), isBoundaryType))
        return fail(operation, "unsupported affine support interface types");
    llvm::SmallVector<AffineSupportTuple> inputs;
    size_t index = 0;
    for (Value value : operation->getOperands()) {
        if (!isQubit(value.getType())) continue;
        if (index >= operands.size()
            || operands[index].size()
                   != static_cast<size_t>(
                       cast<QubitType>(value.getType()).getSize()))
            return fail(
                operation,
                "quantum operand tuple arity or lane width is invalid");
        AffineSupportTuple tuple;
        for (const auto &lane : operands[index++]) {
            if (!lane || !(lane->getEnvironment() == scope))
                return fail(
                    operation,
                    "lane handle is null or belongs to an incompatible scope");
            tuple.push_back(*lane);
        }
        inputs.push_back(std::move(tuple));
    }
    if (index != operands.size())
        return fail(operation, "too many quantum operand tuples");
    if (isa<qpu::ReturnOp>(operation))
        return llvm::SmallVector<AffineQuantumValueState>{};
    auto interface = dyn_cast<InferAffineSupportInterface>(operation);
    if (!interface)
        return fail(operation, "operation has no affine support interface");
    auto indices = freshResultIndices(operation);
    if (llvm::failed(indices))
        return fail(operation, "invalid affine fresh-result declaration");
    llvm::SmallVector<AffineSupportTuple> fresh;
    for (unsigned result : *indices) {
        AffineSupportTuple tuple;
        for (const auto &lane : getPreparedLanes(operation->getResult(result)))
            tuple.push_back(*lane);
        fresh.push_back(std::move(tuple));
    }
    size_t symbols = scope.getNumSymbols();
    auto inferred = interface.inferAffineSupport(scope, inputs, fresh);
    if (llvm::failed(inferred))
        return fail(operation, "affine support inference failed");
    if (scope.getNumSymbols() != symbols)
        return fail(operation, "affine support inference allocated symbols");
    llvm::SmallVector<AffineQuantumValueState> values;
    size_t quantum = 0, freshIndex = 0;
    for (auto [resultIndex, value] : llvm::enumerate(operation->getResults())) {
        if (!isQubit(value.getType())) continue;
        if (quantum >= inferred->size()
            || (*inferred)[quantum].size()
                   != static_cast<size_t>(
                       cast<QubitType>(value.getType()).getSize()))
            return fail(operation, "incomplete affine support result tuple");
        const auto &tuple = (*inferred)[quantum++];
        if (freshIndex < indices->size()
            && (*indices)[freshIndex] == resultIndex) {
            if (tuple != fresh[freshIndex++])
                return fail(
                    operation,
                    "affine support inference changed prepared origins");
        }
        AffineLaneTuple lanes;
        for (const auto &expression : tuple) {
            if (!(expression.getEnvironment() == scope))
                return fail(
                    operation,
                    "affine support result has an incompatible scope");
            lanes.push_back(storage.intern(expression));
        }
        values.push_back({value, std::move(lanes)});
    }
    if (quantum != inferred->size())
        return fail(operation, "too many affine support result tuples");
    return values;
}

llvm::FailureOr<llvm::SmallVector<AffineQuantumValueState>>
AffinePhaseAnalysis::transferOperation(
    Operation* operation,
    llvm::ArrayRef<AffineLaneTuple> operands)
{
    if (circuitFailure) return failure();
    if (failed(checkOperation(operation))) return failure();
    if (failed(seedEntry())) return failure();
    return inferPrimitiveSupport(operation, getEnvironment(), operands);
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

class AffinePhaseDataFlow : public mlir::dataflow::DenseForwardDataFlowAnalysis<
                                AffinePhaseLattice> {
    using Base =
        mlir::dataflow::DenseForwardDataFlowAnalysis<AffinePhaseLattice>;

    bool isSeededEntry(const AffinePhaseLattice &state, Block &block)
    {
        return state.getAnchor().dyn_cast<ProgramPoint*>()
                   == getProgramPointBefore(&block)
               && state.isInitialized() && state.getContext()->isTop();
    }

public:
    MLIR_DEFINE_EXPLICIT_INTERNAL_INLINE_TYPE_ID(AffinePhaseDataFlow)
    AffinePhaseDataFlow(DataFlowSolver &solver, AffinePhaseAnalysis &owner)
            : Base(solver),
              owner(owner)
    {}

    void initializeEquivalentLatticeAnchor(Operation*) override {}

    LogicalResult initialize(Operation* top) override
    {
        if (top == owner.circuit.getOperation()) {
            if (!owner.circuit.getBody().hasOneBlock())
                return owner.fail(
                    owner.circuit,
                    "execution requires a single straight-line block");
            auto &block = owner.circuit.getBody().front();
            if (failed(registerBlock(block))) return failure();
            if (failed(owner.seedEntry())) return failure();
            if (failed(initializeScope(block, block.getArguments())))
                return failure();
        }
        return Base::initialize(top);
    }

    LogicalResult processOperation(Operation* op) override
    {
        if (owner.circuitFailure) return failure();
        if (op == owner.circuit.getOperation()) return success();
        bool formal = op->getParentOp() != owner.circuit;
        auto conditional = dyn_cast<scf::IfOp>(op);
        if (!formal && !conditional) return Base::processOperation(op);

        auto* point = getProgramPointAfter(op);
        if (!formal
            && !getOrCreateFor<mlir::dataflow::Executable>(
                    point,
                    getProgramPointBefore(op->getBlock()))
                    ->isLive())
            return success();
        auto* before = getOrCreateFor<AffinePhaseLattice>(
            point,
            getProgramPointBefore(op));
        if (!before->isInitialized()) return success();
        if (conditional)
            return transferIf(
                point,
                conditional,
                *before,
                getOrCreate<AffinePhaseLattice>(point));
        // Formal arms execute independently of the caller's live paths.
        return visitOperation(
            op,
            *before,
            getOrCreate<AffinePhaseLattice>(point));
    }

    void setToEntryState(AffinePhaseLattice* state) override
    {
        if (!isSeededEntry(*state, owner.circuit.getBody().front()))
            (void)owner.fail(owner.circuit, "invalid affine circuit entry");
    }

    void visitRegionBranchControlFlowTransfer(
        RegionBranchOpInterface branch,
        std::optional<unsigned> regionFrom,
        std::optional<unsigned> regionTo,
        const AffinePhaseLattice &,
        AffinePhaseLattice* after) override
    {
        auto conditional = dyn_cast<scf::IfOp>(branch.getOperation());
        if (!conditional
            || conditional->getParentOfType<qpu::CircuitOp>() != owner.circuit
            || regionFrom || !regionTo
            || *regionTo >= conditional->getNumRegions()) {
            (void)owner.fail(
                branch.getOperation(),
                "unsupported affine region transfer; exits require joint "
                "summary application");
            return;
        }
        auto &region = conditional->getRegion(*regionTo);
        if (region.empty() || !isSeededEntry(*after, region.front())) {
            (void)owner.fail(conditional, "invalid affine formal entry");
            return;
        }
        // A live caller edge must not modify the independently seeded entry.
    }

    LogicalResult visitOperation(
        Operation* operation,
        const AffinePhaseLattice &before,
        AffinePhaseLattice* after) override
    {
        if (owner.circuitFailure) return failure();
        if (!before.isInitialized()) return success();
        ++owner.statistics.visits;
        auto* point = getProgramPointAfter(operation);
        auto &block = *operation->getBlock();
        const auto &scope = before.getContext()->getSignature();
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
                    before.getContext())))
                return failure();
            return publish(after, {}, {}, before.getContext());
        }
        if (isa<qpu::ReturnOp>(operation))
            return publish(after, {}, {}, before.getContext());
        bool quantum = llvm::any_of(operation->getResultTypes(), isQubit)
                       || !operands.empty();
        if (!quantum)
            return publish(
                after,
                operation->getResults(),
                {},
                before.getContext());
        auto values = owner.inferPrimitiveSupport(
            operation,
            scope.getEnvironment(),
            operands);
        if (llvm::failed(values)) return failure();
        return publish(
            after,
            operation->getResults(),
            *values,
            before.getContext());
    }

private:
    const AffinePhaseLattice*
    operandTuple(ProgramPoint* dependent, Block &block, Value value)
    {
        auto* source = value.getParentBlock() == &block
                           ? (isa<BlockArgument>(value)
                                  ? getProgramPointBefore(&block)
                                  : getProgramPointAfter(value.getDefiningOp()))
                           : getProgramPointBefore(&block);
        auto* state = getOrCreateFor<AffinePhaseLattice>(dependent, source);
        return state->isInitialized() ? state : nullptr;
    }

    LogicalResult registerBlock(Block &block)
    {
        for (Operation &operation : block) {
            if (auto conditional = dyn_cast<scf::IfOp>(operation)) {
                if (!conditional.getThenRegion().hasOneBlock()
                    || (conditional.getElseRegion().empty()
                        && conditional.getNumResults())
                    || !llvm::all_of(
                        conditional.getResultTypes(),
                        isBoundaryType))
                    return owner.fail(
                        conditional,
                        "invalid conditional interface");
                for (Region &region : conditional->getRegions()) {
                    if (region.empty()) continue;
                    if (!region.hasOneBlock())
                        return owner.fail(
                            conditional,
                            "if interfaces require single-block regions");
                    auto &body = region.front();
                    auto yield =
                        body.empty()
                            ? scf::YieldOp()
                            : dyn_cast<scf::YieldOp>(body.getTerminator());
                    // Check the complete interface before selecting quantum
                    // lanes.
                    if (body.getNumArguments() || !yield
                        || !llvm::equal(
                            yield.getOperandTypes(),
                            conditional.getResultTypes()))
                        return owner.fail(
                            conditional,
                            "invalid conditional interface");
                    if (failed(registerBlock(body))) return failure();
                }
                continue;
            }
            if (isa<scf::YieldOp>(operation)
                && isa<scf::IfOp>(operation.getParentOp()))
                continue;
            if (failed(owner.checkOperation(&operation))) return failure();
        }
        return success();
    }

    LogicalResult initializeScope(Block &block, ValueRange inputs)
    {
        gf2::SymbolEnvironment formalScope;
        auto &scope = block.getParentOp() == owner.circuit ? owner.environment
                                                           : formalScope;
        if (failed(owner.prepareBlock(block, inputs, scope))) return failure();
        for (auto conditional : block.getOps<scf::IfOp>()) {
            llvm::SetVector<Value> captures;
            // Body eligibility was checked before discovering captures.
            getUsedValuesDefinedAbove(conditional->getRegions(), captures);
            if (!llvm::all_of(captures, [](Value value) {
                    return isBoundaryType(value.getType());
                }))
                return owner.fail(conditional, "invalid conditional interface");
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
            append(captures.getArrayRef(), in);
            append(conditional.getResults(), out);
            formalSignatures.try_emplace(
                conditional,
                *gf2::RelationSignature::create(formal, in, out));
            for (Region &region : conditional->getRegions())
                if (!region.empty()
                    && failed(initializeScope(
                        region.front(),
                        captures.getArrayRef())))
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
        const auto* entry = getOrCreateFor<AffinePhaseLattice>(
            point,
            getProgramPointBefore(&block));
        if (!entry->isInitialized()) return success();
        const auto &signature =
            formalSignatures.find(block.getParentOp())->second;
        AffineLaneTuple inputs, outputs;
        for (const auto &input : entry->getBindings())
            llvm::append_range(inputs, input.lanes);
        for (const auto &tuple : operands) llvm::append_range(outputs, tuple);
        auto relation = summarizeArm(*context, inputs, outputs, signature);
        if (llvm::failed(relation))
            return owner.fail(block.getParentOp(), "invalid arm summary");
        auto* state = getOrCreate<ArmSummaryState>(point);
        auto changed = state->join(*relation);
        if (llvm::failed(changed))
            return owner.fail(block.getParentOp(), "incompatible arm summary");
        propagateIfChanged(state, *changed);
        return success();
    }

    LogicalResult transferIf(
        ProgramPoint* point,
        scf::IfOp operation,
        const AffinePhaseLattice &before,
        AffinePhaseLattice* after)
    {
        const auto &context = *before.getContext();
        const auto &scope = context.getSignature();
        const auto &signature = formalSignatures.find(operation)->second;
        bool actual = operation->getParentOp() == owner.circuit;
        std::optional<bool> condition;
        // Caller constants select applications, never reusable arm summaries.
        if (actual) {
            auto* lattice = getOrCreateFor<
                mlir::dataflow::Lattice<mlir::dataflow::ConstantValue>>(
                point,
                operation.getCondition());
            if (lattice->getValue().isUninitialized()) return success();
            if (auto value = dyn_cast_or_null<IntegerAttr>(
                    lattice->getValue().getConstantValue()))
                condition = !value.getValue().isZero();
        }
        auto joined = gf2::GF2AffineRelation::bottom(signature);
        for (Region &region : operation->getRegions()) {
            if (region.empty()) continue;
            bool thenArm = &region == &operation.getThenRegion();
            if (condition && *condition != thenArm) continue;
            if (actual) {
                auto* executable = getOrCreateFor<mlir::dataflow::Executable>(
                    point,
                    getProgramPointBefore(&region.front()));
                if (!executable->isLive()) return success();
            }
            auto* summary = getOrCreateFor<ArmSummaryState>(
                point,
                getProgramPointAfter(region.front().getTerminator()));
            if (!summary->getRelation()) return success();
            auto hull = joined.join(*summary->getRelation());
            if (llvm::failed(hull))
                return owner.fail(
                    operation,
                    "incompatible conditional summaries");
            joined = std::move(*hull);
        }
        if (operation.getElseRegion().empty() && (!condition || !*condition)) {
            auto hull = joined.join(gf2::GF2AffineRelation::top(signature));
            if (llvm::failed(hull))
                return owner.fail(
                    operation,
                    "incompatible conditional summaries");
            joined = std::move(*hull);
        }
        llvm::SmallVector<gf2::AffineExpr> incoming;
        const auto* formalEntry = getOrCreateFor<AffinePhaseLattice>(
            point,
            getProgramPointBefore(&operation.getThenRegion().front()));
        if (!formalEntry->isInitialized()) return success();
        for (const auto &binding : formalEntry->getBindings()) {
            Value capture = binding.value;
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
            auto lanes = owner.getPreparedLanes(result);
            for (const auto &lane : lanes)
                for (size_t symbol : scope.getSymbols())
                    if (*lane->getCoefficient(symbol))
                        outputs.push_back(symbol);
            values.push_back({result, std::move(lanes)});
        }
        for (size_t symbol : scope.getSymbols())
            if (!llvm::is_contained(outputs, symbol))
                retained.push_back(symbol);
        // Keep all history; only these unused result coordinates are fresh.
        auto caller = context.project(retained, {});
        auto resultSignature = gf2::RelationSignature::create(
            scope.getEnvironment(),
            retained,
            outputs);
        if (llvm::failed(caller) || llvm::failed(resultSignature))
            return owner.fail(
                operation,
                "invalid conditional caller interface");
        auto application = joined.apply(incoming, *caller, *resultSignature);
        if (llvm::failed(application))
            return owner.fail(operation, "invalid conditional application");
        auto relation = gf2::GF2AffineRelation::fromEquations(
            scope,
            application->relation.getConstraints());
        if (llvm::failed(relation))
            return owner.fail(operation, "invalid conditional result relation");
        auto contextAfter = std::make_shared<const gf2::GF2AffineRelation>(
            std::move(*relation));
        return publish(
            after,
            operation.getResults(),
            values,
            std::move(contextAfter));
    }

    LogicalResult publish(
        AffinePhaseLattice* state,
        ValueRange outputs,
        llvm::ArrayRef<AffineQuantumValueState> values,
        AffinePhaseRelationRef context)
    {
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
    // Transitional schema until arm summaries are read directly from dense end
    // states.
    llvm::DenseMap<Operation*, gf2::RelationSignature> formalSignatures;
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

const AffinePhaseLattice* AffinePhaseAnalysis::lookupTuple(Value value) const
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
    auto* state = solver->lookupState<AffinePhaseLattice>(point);
    return state && state->isInitialized() ? state : nullptr;
}

LogicalResult AffinePhaseAnalysis::analyze()
{
    if (completed || circuitFailure) return success(!circuitFailure);
    completed = true;
    if (!circuit) return fail(nullptr, "missing circuit root");
    if (!solver)
        solver = std::make_unique<DataFlowSolver>(
            DataFlowConfig().setInterprocedural(false));
    // Scope validation must precede the framework analyses' recursive setup.
    solver->load<AffinePhaseDataFlow>(*this);
    solver->load<mlir::dataflow::DeadCodeAnalysis>();
    solver->load<mlir::dataflow::SparseConstantPropagation>();
    auto* ownership =
        solver->load<mlir::quantum::dataflow::LinearUseAnalysis>();
    if (failed(solver->initializeAndRun(circuit)))
        return fail(circuit, "dataflow solver failed");
    // Entry and edge hooks return void and retain their failures here.
    if (circuitFailure) return failure();
    if (ownership->hasViolations())
        return fail(
            ownership->getViolations().front()->getOwner(),
            "quantum operands must be uniquely consumed on each executable "
            "path");
    auto unresolved = circuit.walk([&](Operation* operation) {
        if (operation == circuit.getOperation()) return WalkResult::advance();
        auto* state = solver->lookupState<AffinePhaseLattice>(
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
                          : solver->lookupState<AffinePhaseLattice>(
                                solver->getProgramPointBefore(block));
        auto* final = solver->lookupState<AffinePhaseLattice>(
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

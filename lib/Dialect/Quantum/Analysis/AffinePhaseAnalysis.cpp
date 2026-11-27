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
#include <mlir/Interfaces/ControlFlowInterfaces.h>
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
    if (isa<RegionBranchOpInterface>(op)) {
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
            SOp,
            SdgOp>(operation)) {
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

static bool hasCompleteForwarding(
    RegionBranchOpInterface branch,
    RegionBranchPoint source,
    RegionSuccessor target)
{
    auto operands = branch.getSuccessorOperands(source, target);
    auto inputs = branch.getSuccessorInputs(target);
    ValueRange expected =
        target.isOperation()
            ? branch->getResults()
            : ValueRange(target.getSuccessor()->front().getArguments());
    return llvm::equal(inputs, expected)
           && llvm::equal(operands.getTypes(), inputs.getTypes());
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
            auto type = owner.circuit.getFunctionType();
            if (!llvm::all_of(type.getInputs(), isBoundaryType)
                || !llvm::all_of(type.getResults(), isBoundaryType))
                return owner.fail(
                    owner.circuit,
                    "unsupported circuit boundary types");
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
        auto conditional = dyn_cast<RegionBranchOpInterface>(op);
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
            return transferConditional(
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
        if (branch->getParentOfType<qpu::CircuitOp>() != owner.circuit
            || regionFrom || !regionTo
            || *regionTo >= branch->getNumRegions()) {
            (void)owner.fail(
                branch.getOperation(),
                "unsupported affine region transfer; exits require joint "
                "summary application");
            return;
        }
        auto &region = branch->getRegion(*regionTo);
        if (region.empty() || !isSeededEntry(*after, region.front())) {
            (void)owner.fail(
                branch.getOperation(),
                "invalid affine formal entry");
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
        auto* point = getProgramPointAfter(operation);
        auto &block = *operation->getBlock();
        const auto &scope = before.getContext()->getSignature();
        llvm::SmallVector<AffineLaneTuple> operands;
        ValueRange forwarded = operation->getOperands();
        if (auto terminator =
                dyn_cast<RegionBranchTerminatorOpInterface>(operation))
            forwarded = terminator.getSuccessorOperands(
                RegionSuccessor(operation->getParentOp()));
        for (Value value : forwarded) {
            if (!isQubit(value.getType())) continue;
            auto* input = operandTuple(point, block, value);
            if (!input) return success();
            auto* member = input->lookup(value);
            if (!member)
                return owner.fail(operation, "missing quantum tuple member");
            operands.push_back(member->lanes);
        }
        if (isa<RegionBranchTerminatorOpInterface, qpu::ReturnOp>(operation))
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
            // Interface plumbing does not broaden affine eligibility.
            if (isa<scf::IfOp>(operation)) {
                auto branch = cast<RegionBranchOpInterface>(&operation);
                if (!operation.getRegion(0).hasOneBlock()
                    || !llvm::all_of(
                        operation.getResultTypes(),
                        isBoundaryType))
                    return owner.fail(
                        &operation,
                        "invalid conditional interface");
                llvm::SmallVector<RegionSuccessor> entries;
                branch.getSuccessorRegions(
                    RegionBranchPoint::parent(),
                    entries);
                for (auto entry : entries)
                    if (!hasCompleteForwarding(
                            branch,
                            RegionBranchPoint::parent(),
                            entry))
                        return owner.fail(
                            &operation,
                            "invalid conditional interface");
                for (Region &region : operation.getRegions()) {
                    if (region.empty()) continue;
                    if (!region.hasOneBlock())
                        return owner.fail(
                            &operation,
                            "if interfaces require single-block regions");
                    auto &body = region.front();
                    auto terminator =
                        body.empty()
                            ? RegionBranchTerminatorOpInterface()
                            : dyn_cast<RegionBranchTerminatorOpInterface>(
                                  body.back());
                    if (body.getNumArguments() || !terminator)
                        return owner.fail(
                            &operation,
                            "invalid conditional interface");
                    llvm::SmallVector<RegionSuccessor> exits;
                    branch.getSuccessorRegions(
                        RegionBranchPoint(terminator),
                        exits);
                    for (auto exit : exits)
                        if (exit != &operation
                            || !hasCompleteForwarding(
                                branch,
                                RegionBranchPoint(terminator),
                                exit))
                            return owner.fail(
                                &operation,
                                "invalid conditional interface");
                    if (failed(registerBlock(body))) return failure();
                }
                continue;
            }
            if (isa<RegionBranchTerminatorOpInterface>(operation)
                && isa<RegionBranchOpInterface>(operation.getParentOp()))
                continue;
            if (failed(owner.checkOperation(&operation))) return failure();
        }
        return success();
    }

    LogicalResult initializeScope(Block &block, ValueRange inputs)
    {
        gf2::SymbolEnvironment scope;
        if (failed(owner.prepareBlock(block, inputs, scope))) return failure();
        for (Operation &operation : block) {
            auto conditional = dyn_cast<RegionBranchOpInterface>(&operation);
            if (!conditional) continue;
            llvm::SetVector<Value> captures;
            // Body eligibility was checked before discovering captures.
            getUsedValuesDefinedAbove(conditional->getRegions(), captures);
            if (!llvm::all_of(captures, [](Value value) {
                    return isBoundaryType(value.getType());
                }))
                return owner.fail(
                    conditional.getOperation(),
                    "invalid conditional interface");
            for (Region &region : conditional->getRegions())
                if (!region.empty()
                    && failed(initializeScope(
                        region.front(),
                        captures.getArrayRef())))
                    return failure();
        }
        return success();
    }

    LogicalResult transferConditional(
        ProgramPoint* point,
        RegionBranchOpInterface branch,
        const AffinePhaseLattice &before,
        AffinePhaseLattice* after)
    {
        auto* operation = branch.getOperation();
        auto destination = RegionSuccessor(operation);
        auto results = branch.getSuccessorInputs(destination);
        const auto &context = *before.getContext();
        const auto &scope = context.getSignature();
        const auto* entry = getOrCreateFor<AffinePhaseLattice>(
            point,
            getProgramPointBefore(&operation->getRegion(0).front()));
        if (!entry->isInitialized()) return success();
        gf2::SymbolEnvironment temporary;
        llvm::SmallVector<size_t> in, out;
        for (const auto &binding : entry->getBindings())
            for (size_t i = 0; i < binding.lanes.size(); ++i)
                in.push_back(temporary.addSymbol());
        for (Type type : results.getTypes())
            if (isQubit(type))
                for (int64_t i = 0; i < cast<QubitType>(type).getSize(); ++i)
                    out.push_back(temporary.addSymbol());
        auto signature = gf2::RelationSignature::create(temporary, in, out);
        if (llvm::failed(signature))
            return owner.fail(operation, "invalid conditional interface");
        llvm::SmallVector<RegionBranchPoint> predecessors;
        if (operation->getParentOp() == owner.circuit) {
            auto* live =
                getOrCreateFor<mlir::dataflow::PredecessorState>(point, point);
            if (!live->allPredecessorsKnown())
                return owner.fail(
                    operation,
                    "unknown conditional predecessors");
            for (Operation* predecessor : live->getKnownPredecessors())
                predecessors.push_back(
                    predecessor == operation
                        ? RegionBranchPoint::parent()
                        : RegionBranchPoint(
                              cast<RegionBranchTerminatorOpInterface>(
                                  predecessor)));
            if (predecessors.empty()) return success();
        } else {
            // Structural predecessors keep formal summaries caller-independent.
            branch.getPredecessors(destination, predecessors);
        }
        auto joined = gf2::GF2AffineRelation::bottom(*signature);
        for (auto predecessor : predecessors) {
            if (predecessor.isParent()) {
                // An absent else bypasses the regions without changing
                // captures.
                auto hull =
                    joined.join(gf2::GF2AffineRelation::top(*signature));
                if (llvm::failed(hull))
                    return owner.fail(
                        operation,
                        "incompatible conditional summaries");
                joined = std::move(*hull);
                continue;
            }
            auto terminator = predecessor.getTerminatorPredecessorOrNull();
            auto &block = *terminator->getBlock();
            auto* end = getOrCreateFor<AffinePhaseLattice>(
                point,
                getProgramPointAfter(block.getTerminator()));
            auto* armEntry = getOrCreateFor<AffinePhaseLattice>(
                point,
                getProgramPointBefore(&block));
            if (!end->isInitialized() || !armEntry->isInitialized())
                return success();
            AffineLaneTuple armInputs, outputs;
            for (const auto &binding : armEntry->getBindings())
                llvm::append_range(armInputs, binding.lanes);
            for (Value yielded :
                 branch.getSuccessorOperands(predecessor, destination)) {
                if (!isQubit(yielded.getType())) continue;
                auto* producer = operandTuple(point, block, yielded);
                if (!producer) return success();
                auto* binding = producer->lookup(yielded);
                if (!binding)
                    return owner.fail(operation, "missing conditional yield");
                llvm::append_range(outputs, binding->lanes);
            }
            auto summary = summarizeArm(
                *end->getContext(),
                armInputs,
                outputs,
                *signature);
            if (llvm::failed(summary))
                return owner.fail(operation, "invalid arm summary");
            auto hull = joined.join(*summary);
            if (llvm::failed(hull))
                return owner.fail(
                    operation,
                    "incompatible conditional summaries");
            joined = std::move(*hull);
        }
        llvm::SmallVector<gf2::AffineExpr> incoming;
        for (const auto &binding : entry->getBindings()) {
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
        for (Value result : results) {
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
            application->getConstraints());
        if (llvm::failed(relation))
            return owner.fail(operation, "invalid conditional result relation");
        auto contextAfter = std::make_shared<const gf2::GF2AffineRelation>(
            std::move(*relation));
        return publish(after, results, values, std::move(contextAfter));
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

const AffinePhaseLattice*
AffinePhaseAnalysis::getStateAfter(Operation* operation) const
{
    if (!completed || circuitFailure || !operation
        || operation->getParentOfType<qpu::CircuitOp>() != circuit)
        return nullptr;
    return solver->lookupState<AffinePhaseLattice>(
        solver->getProgramPointAfter(operation));
}

const AffinePhaseLattice* AffinePhaseAnalysis::getEntryState(Block* block) const
{
    if (!completed || circuitFailure || !block) return nullptr;
    auto* parent = block->getParentOp();
    if (!parent
        || (parent != circuit
            && parent->getParentOfType<qpu::CircuitOp>() != circuit))
        return nullptr;
    return solver->lookupState<AffinePhaseLattice>(
        solver->getProgramPointBefore(block));
}

const AffineQuantumValueState*
AffinePhaseAnalysis::lookup(Value value, Block &scope) const
{
    if (!value || !isQubit(value.getType())) return nullptr;
    auto* state = value.getParentBlock() != &scope || isa<BlockArgument>(value)
                      ? getEntryState(&scope)
                      : getStateAfter(value.getDefiningOp());
    return state ? state->lookup(value) : nullptr;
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

llvm::FailureOr<llvm::SmallVector<AffinePhaseCandidate>>
AffinePhaseAnalysis::collectPhaseCandidates()
{
    if (failed(analyze())) return failure();
    llvm::SmallVector<AffinePhaseCandidate> candidates;
    circuit.walk<WalkOrder::PreOrder>([&](Operation* operation) {
        if (!isa<RzOp, TOp, TdgOp, SOp, SdgOp>(operation)) return;
        auto* block = operation->getBlock();
        auto* live = solver->lookupState<mlir::dataflow::Executable>(
            solver->getProgramPointBefore(block));
        if (!live || !live->isLive()) return;
        auto value = operation->getOperand(0);
        auto* input = lookup(value, *block);
        auto* final = solver->lookupState<AffinePhaseLattice>(
            solver->getProgramPointAfter(block->getTerminator()));
        AffineLaneTuple predicates;
        for (const auto &lane : input->lanes) {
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

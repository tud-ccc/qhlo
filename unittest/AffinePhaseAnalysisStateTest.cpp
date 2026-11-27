/// Tests dense joint state and atomic quantum bindings.
///
/// @file

#include "quantum-mlir/Dialect/Quantum/Analysis/AffinePhaseAnalysisState.h"

#include "GF2TestOracle.h"
#include "quantum-mlir/Dialect/Quantum/IR/QuantumOps.h"

#include <algorithm>
#include <doctest/doctest.h>
#include <mlir/IR/Block.h>
#include <mlir/IR/BuiltinTypes.h>

namespace {

using mlir::quantum::AffinePhaseLattice;
using mlir::quantum::AffinePhaseAnalysisStorage;
using mlir::quantum::AffineLaneTuple;
using mlir::quantum::AffineQuantumValueState;
using mlir::quantum::alignAffinePhaseRelation;
using mlir::quantum::gf2::AffineExpr;
using mlir::quantum::gf2::AffineGeneratorForm;
using mlir::quantum::gf2::GF2AffineRelation;
using mlir::quantum::gf2::PredicateProof;
using mlir::quantum::gf2::RelationSignature;
using mlir::quantum::gf2::SymbolEnvironment;

template<typename T>
T take(llvm::FailureOr<T> result)
{
    REQUIRE(llvm::succeeded(result));
    return std::move(*result);
}

llvm::FailureOr<mlir::ChangeResult> join(
    mlir::quantum::AffinePhaseLattice &state,
    const GF2AffineRelation &relation)
{
    return state.join(
        std::make_shared<const GF2AffineRelation>(relation),
        {},
        {});
}

bool changed(llvm::FailureOr<mlir::ChangeResult> result)
{ return take(std::move(result)) == mlir::ChangeResult::Change; }

RelationSignature signature(size_t inputs, size_t outputs)
{
    SymbolEnvironment environment;
    llvm::SmallVector<size_t> in, out;
    for (size_t i = 0; i < inputs; ++i) in.push_back(environment.addSymbol());
    for (size_t i = 0; i < outputs; ++i) out.push_back(environment.addSymbol());
    return take(RelationSignature::create(environment, in, out));
}

AffineExpr variable(const RelationSignature &signature, size_t slot)
{
    return take(
        AffineExpr::variable(
            signature.getEnvironment(),
            signature.getSymbols()[slot]));
}

AffineExpr parity(
    const RelationSignature &signature,
    llvm::ArrayRef<size_t> slots,
    bool constant = false)
{
    auto result = constant ? AffineExpr::one(signature.getEnvironment())
                           : AffineExpr::zero(signature.getEnvironment());
    for (size_t slot : slots)
        result = take(result.xorWith(variable(signature, slot)));
    return result;
}

GF2AffineRelation exchange(const RelationSignature &sig)
{
    return take(
        GF2AffineRelation::fromEquations(
            sig,
            {parity(sig, {0, 3}), parity(sig, {1, 2})}));
}

bool contains(const GF2AffineRelation &relation, unsigned assignment)
{
    const auto &sig = relation.getSignature();
    gf2_test::checkBudget({sig.getNumCoordinates()});
    llvm::SmallVector<bool> inputs, outputs;
    for (size_t i = 0; i < sig.getNumInputs(); ++i)
        inputs.push_back((assignment >> i) & 1);
    for (size_t i = 0; i < sig.getNumOutputs(); ++i)
        outputs.push_back((assignment >> (sig.getNumInputs() + i)) & 1);
    return take(relation.contains(inputs, outputs));
}

struct Types {
    mlir::MLIRContext context;
    mlir::DataFlowSolver solver;
    mlir::Block anchor;
    mlir::ProgramPoint* point()
    { return solver.getProgramPointBefore(&anchor); }
    Types() { context.loadDialect<mlir::quantum::QuantumDialect>(); }
    mlir::Type qubit(size_t width = 1)
    { return mlir::quantum::QubitType::get(&context, width); }
};

} // namespace

TEST_CASE("Affine phase joint state separates initialization bottom and top")
{
    Types types;
    auto sig = signature(1, 1);
    AffinePhaseLattice state(types.point());
    CHECK_FALSE(state.getContext());
    CHECK(
        take(join(state, GF2AffineRelation::bottom(sig)))
        == mlir::ChangeResult::Change);
    auto bottom = state.getContext();
    CHECK(bottom->isBottom());
    CHECK(
        take(join(state, GF2AffineRelation::bottom(sig)))
        == mlir::ChangeResult::NoChange);
    CHECK(state.getContext() == bottom);
    CHECK(
        take(join(state, GF2AffineRelation::top(sig)))
        == mlir::ChangeResult::Change);
    CHECK(state.getContext()->isTop());
    CHECK(bottom->isBottom());
    CHECK(
        take(join(state, GF2AffineRelation::bottom(sig)))
        == mlir::ChangeResult::NoChange);
    CHECK(llvm::failed(join(state, GF2AffineRelation::top(signature(0, 0)))));
}

TEST_CASE("Affine phase joint growth preserves XOR and historical contexts")
{
    Types types;
    auto sig = signature(2, 2);
    auto identity = take(GF2AffineRelation::identity(sig));
    auto swapped = exchange(sig);
    AffinePhaseLattice state(types.point());
    changed(join(state, identity));
    auto original = state.getContext();
    CHECK(state.getContext() == original);
    CHECK(
        take(original->proveEqual(variable(sig, 0), variable(sig, 2)))
        == PredicateProof::Proven);
    auto normal = take(original->normalize(variable(sig, 0)));
    CHECK(changed(join(state, swapped)));
    CHECK(state.getContext() != original);
    auto current = state.getContext();

    CHECK(
        take(current->proveEqual(variable(sig, 0), variable(sig, 2)))
        == PredicateProof::NotProven);
    CHECK(
        take(current->proveZero(parity(sig, {0, 1, 2, 3})))
        == PredicateProof::Proven);
    CHECK(take(current->project({0, 1}, {0})).isTop());
    CHECK(take(current->project({0, 1}, {1})).isTop());
    for (unsigned point = 0; point < 16; ++point) {
        CHECK(
            contains(*current, point)
            == gf2_test::satisfies({0b1111}, 4, point));
        if (contains(identity, point) || contains(swapped, point))
            CHECK(contains(*current, point));
    }
    CHECK_FALSE(changed(join(state, identity)));
    CHECK_FALSE(changed(join(state, swapped)));
    CHECK(state.getContext() == current);
    CHECK(take(original->normalize(variable(sig, 0))) == normal);
    CHECK(take(current->normalize(variable(sig, 0))) != normal);

    AffinePhaseLattice reverse(types.point());
    changed(join(reverse, swapped));
    changed(join(reverse, identity));
    CHECK(*reverse.getContext() == *state.getContext());

    // Restricting after hull admits outputs neither restricted arm admits.
    auto equalInputs = parity(sig, {0, 1});
    auto restrictedIdentity = take(identity.restrict({equalInputs}));
    auto restrictedExchange = take(swapped.restrict({equalInputs}));
    CHECK(restrictedIdentity == restrictedExchange);
    auto beforeHull = take(restrictedIdentity.join(restrictedExchange));
    auto afterHull = take(current->restrict({equalInputs}));
    CHECK(
        take(beforeHull.proveEqual(variable(sig, 0), variable(sig, 2)))
        == PredicateProof::Proven);
    CHECK(
        take(afterHull.proveEqual(variable(sig, 0), variable(sig, 2)))
        == PredicateProof::NotProven);
}

TEST_CASE("Affine phase alignment preserves semantic identity across renaming")
{
    Types types;
    auto target = signature(2, 2);
    auto source = signature(2, 2);
    auto original = take(GF2AffineRelation::identity(target));
    auto form = take(GF2AffineRelation::identity(source)).toGenerators();
    llvm::SmallVector<mlir::quantum::gf2::Vector> directions(
        form.getDirections());
    directions.push_back(directions.front());
    std::reverse(directions.begin(), directions.end());
    auto redundant = GF2AffineRelation::fromGenerators(take(
        AffineGeneratorForm::create(source, *form.getBasePoint(), directions)));
    AffinePhaseLattice state(types.point());
    changed(join(state, original));
    auto snapshot = state.getContext();
    CHECK(llvm::failed(join(state, redundant)));
    CHECK_FALSE(changed(join(
        state,
        take(alignAffinePhaseRelation(redundant, target, {1, 0}, {1, 0})))));
    CHECK(state.getContext() == snapshot);
    CHECK(
        llvm::failed(
            alignAffinePhaseRelation(redundant, target, {0, 0}, {0, 1})));
    CHECK(
        llvm::failed(alignAffinePhaseRelation(
            GF2AffineRelation::bottom(source),
            target,
            {0, 1},
            {2, 0})));
    CHECK(
        llvm::failed(
            alignAffinePhaseRelation(redundant, signature(1, 2), {0}, {0, 1})));
    CHECK(
        llvm::failed(alignAffinePhaseRelation(redundant, target, {0}, {0, 1})));
    CHECK(state.getContext() == snapshot);
    CHECK(take(alignAffinePhaseRelation(
                   GF2AffineRelation::bottom(source),
                   target,
                   {0, 1},
                   {0, 1}))
              .isBottom());
    CHECK(target.getEnvironment().getNumSymbols() == 4);
    CHECK(source.getEnvironment().getNumSymbols() == 4);
}

TEST_CASE("Affine phase tuple updates are atomic and retain immutable contexts")
{
    Types types;
    mlir::Block block;
    auto location = mlir::UnknownLoc::get(&types.context);
    auto a = block.addArgument(types.qubit(), location);
    auto classical =
        block.addArgument(mlir::Float64Type::get(&types.context), location);
    auto b = block.addArgument(types.qubit(), location);
    auto sig = signature(2, 2);
    auto identity = std::make_shared<const GF2AffineRelation>(
        take(GF2AffineRelation::identity(sig)));
    AffinePhaseAnalysisStorage storage;
    llvm::SmallVector<AffineQuantumValueState> values{
        {a, {storage.intern(variable(sig, 2))}},
        {b, {storage.intern(variable(sig, 3))}}
    };
    llvm::SmallVector<mlir::Value> outputs{a, classical, b};
    AffinePhaseLattice state(types.point());
    state.prepareBindings({values[1]});
    CHECK_FALSE(state.isInitialized());
    CHECK(state.lookup(a) == nullptr);
    CHECK(state.getBindings()[0].lanes == values[1].lanes);
    CHECK(llvm::failed(state.join(identity, outputs, {values[0]})));
    CHECK_FALSE(state.isInitialized());
    CHECK(
        take(state.join(identity, outputs, values))
        == mlir::ChangeResult::Change);
    CHECK(state.getContext() == identity);
    CHECK(state.lookup(a)->lanes == values[0].lanes);
    CHECK(state.lookup(b)->lanes == values[1].lanes);
    CHECK(state.lookup(classical) == nullptr);

    auto top =
        std::make_shared<const GF2AffineRelation>(GF2AffineRelation::top(sig));
    auto rebound = values;
    rebound[1].lanes = {storage.intern(variable(sig, 2))};
    CHECK(llvm::failed(state.join(top, outputs, rebound)));
    CHECK(llvm::failed(state.join(top, outputs, {values[0]})));
    CHECK(state.getContext() == identity);
    CHECK(state.lookup(b)->lanes == values[1].lanes);
    CHECK(
        take(state.join(
            std::make_shared<const GF2AffineRelation>(*identity),
            outputs,
            values))
        == mlir::ChangeResult::NoChange);
    CHECK(state.getContext() == identity);
    CHECK(take(state.join(top, outputs, values)) == mlir::ChangeResult::Change);
    CHECK(state.getContext()->isTop());
    CHECK(
        take(identity->proveEqual(variable(sig, 0), variable(sig, 2)))
        == PredicateProof::Proven);
    CHECK(
        take(state.getContext()->proveEqual(variable(sig, 0), variable(sig, 2)))
        == PredicateProof::NotProven);
    CHECK(llvm::failed(state.join({}, outputs, values)));
}

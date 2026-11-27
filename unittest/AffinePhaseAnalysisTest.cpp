/// Tests analysis ownership, API contracts, and rewrite semantics.

#include "quantum-mlir/Dialect/Quantum/Analysis/AffinePhaseAnalysis.h"

#include "quantum-mlir/Dialect/Quantum/IR/QuantumOps.h"
#include "quantum-mlir/Dialect/Quantum/Transforms/Passes.h"

#include <cmath>
#include <complex>
#include <doctest/doctest.h>
#include <llvm/ADT/STLExtras.h>
#include <llvm/Support/raw_ostream.h>
#include <memory>
#include <mlir/Dialect/Arith/IR/Arith.h>
#include <mlir/Dialect/SCF/IR/SCF.h>
#include <mlir/IR/BuiltinOps.h>
#include <mlir/IR/Diagnostics.h>
#include <mlir/IR/Verifier.h>
#include <mlir/Parser/Parser.h>
#include <mlir/Pass/PassManager.h>
#include <string>
#include <utility>
#include <vector>

namespace {

using mlir::quantum::AffinePhaseAnalysis;
using mlir::quantum::gf2::GF2AffineRelation;
using mlir::quantum::gf2::PredicateProof;
using mlir::quantum::provePhasePredicatesEqual;

template<typename T>
T checked(llvm::FailureOr<T> result)
{
    REQUIRE(llvm::succeeded(result));
    return std::move(*result);
}

struct Fixture {
    mlir::MLIRContext context;

    Fixture()
    {
        context.loadDialect<
            mlir::qpu::QPUDialect,
            mlir::quantum::QuantumDialect,
            mlir::arith::ArithDialect,
            mlir::scf::SCFDialect>();
    }

    mlir::OwningOpRef<mlir::ModuleOp> circuit(llvm::StringRef body)
    {
        auto module = mlir::parseSourceString<mlir::ModuleOp>(
            ("module { qpu.module @test {\n"
             "\"qpu.circuit\"() <{sym_name = \"test\", function_type = "
             "(!quantum.qubit<2>, f64, f64) -> (!quantum.qubit<2>)}> ({\n"
             "^bb0(%q: !quantum.qubit<2>, %alpha: f64, %beta: f64):\n"
             + body + "\n}) : () -> ()\n}}\n")
                .str(),
            &context);
        REQUIRE(module);
        return module;
    }
};

mlir::qpu::CircuitOp firstCircuit(mlir::ModuleOp module)
{
    auto qpu = *module.getOps<mlir::qpu::QPUModuleOp>().begin();
    return *qpu.getOps<mlir::qpu::CircuitOp>().begin();
}

std::string print(mlir::Operation* operation)
{
    std::string text;
    llvm::raw_string_ostream stream(text);
    operation->print(stream);
    return text;
}

struct ObserveAnalysis : mlir::PassWrapper<
                             ObserveAnalysis,
                             mlir::OperationPass<mlir::ModuleOp>> {
    MLIR_DEFINE_EXPLICIT_INTERNAL_INLINE_TYPE_ID(ObserveAnalysis)
    explicit ObserveAnalysis(std::vector<bool>* cached) : cached(cached) {}

    void runOnOperation() override
    {
        auto circuit = firstCircuit(getOperation());
        auto manager = getAnalysisManager().nest(circuit);
        cached->push_back(
            manager.getCachedAnalysis<AffinePhaseAnalysis>().has_value());
        if (mlir::failed(
                getChildAnalysis<AffinePhaseAnalysis>(circuit).analyze()))
            return signalPassFailure();
        markAllAnalysesPreserved();
    }

    std::vector<bool>* cached;
};

/// Small unitary oracle, independent of affine predicates and transfers.
std::vector<std::complex<double>> unitary(mlir::qpu::CircuitOp circuit)
{
    auto &block = circuit.getBody().front();
    llvm::DenseMap<mlir::Value, llvm::SmallVector<size_t>> wires;
    llvm::DenseMap<mlir::Value, double> angles;
    size_t width = 0, angle = 0;
    const double samples[] = {0.37, -0.81, 1.13};
    for (auto argument : block.getArguments()) {
        if (auto type =
                mlir::dyn_cast<mlir::quantum::QubitType>(argument.getType())) {
            auto &lanes = wires[argument];
            for (int64_t i = 0; i < type.getSize(); ++i)
                lanes.push_back(width++);
        } else {
            REQUIRE(angle < 3);
            angles[argument] = samples[angle++];
        }
    }
    REQUIRE(width <= 3);
    size_t dimension = size_t(1) << width;
    std::vector<std::complex<double>> matrix(dimension * dimension);
    for (size_t input = 0; input < dimension; ++input) {
        std::vector<std::complex<double>> state(dimension);
        state[input] = 1;
        for (mlir::Operation &operation : block) {
            if (auto add = mlir::dyn_cast<mlir::arith::AddFOp>(operation)) {
                REQUIRE(angles.contains(add.getLhs()));
                REQUIRE(angles.contains(add.getRhs()));
                angles[add.getResult()] =
                    angles.lookup(add.getLhs()) + angles.lookup(add.getRhs());
            } else if (
                auto split =
                    mlir::dyn_cast<mlir::quantum::SplitOp>(operation)) {
                auto incoming = wires.lookup(split.getInput());
                size_t offset = 0;
                for (auto result : split.getResult()) {
                    size_t count =
                        mlir::cast<mlir::quantum::QubitType>(result.getType())
                            .getSize();
                    wires[result] = llvm::SmallVector<size_t>(
                        incoming.begin() + offset,
                        incoming.begin() + offset + count);
                    offset += count;
                }
            } else if (
                auto merge =
                    mlir::dyn_cast<mlir::quantum::MergeOp>(operation)) {
                auto &lanes = wires[merge.getResult()];
                lanes.clear();
                for (auto operand : merge->getOperands())
                    llvm::append_range(lanes, wires.lookup(operand));
            } else if (
                auto cnot = mlir::dyn_cast<mlir::quantum::CNOTOp>(operation)) {
                auto control = wires.lookup(cnot.getInput());
                auto target = wires.lookup(cnot.getTarget());
                for (auto [c, t] : llvm::zip_equal(control, target))
                    for (size_t basis = 0; basis < dimension; ++basis)
                        if (((basis >> c) & 1) && !((basis >> t) & 1))
                            std::swap(
                                state[basis],
                                state[basis ^ (size_t(1) << t)]);
                wires[cnot.getControlOut()] = control;
                wires[cnot.getTargetOut()] = target;
            } else if (mlir::isa<mlir::qpu::ReturnOp>(operation)) {
                llvm::SmallVector<size_t> outputs;
                for (auto operand : operation.getOperands())
                    llvm::append_range(outputs, wires.lookup(operand));
                REQUIRE(outputs.size() == width);
                for (size_t basis = 0; basis < dimension; ++basis) {
                    size_t output = 0;
                    for (auto [lane, wire] : llvm::enumerate(outputs))
                        output |= ((basis >> wire) & 1) << lane;
                    matrix[input * dimension + output] = state[basis];
                }
            } else {
                REQUIRE(
                    mlir::isa<mlir::quantum::HOp, mlir::quantum::RzOp>(
                        operation));
                auto lanes = wires.lookup(operation.getOperand(0));
                for (size_t wire : lanes) {
                    size_t bit = size_t(1) << wire;
                    for (size_t basis = 0; basis < dimension; ++basis) {
                        if (mlir::isa<mlir::quantum::RzOp>(operation)) {
                            REQUIRE(angles.contains(operation.getOperand(1)));
                            double theta =
                                angles.lookup(operation.getOperand(1));
                            state[basis] *= std::polar(
                                1.0,
                                theta * ((basis & bit) ? 0.5 : -0.5));
                        } else if (!(basis & bit)) {
                            auto &other = state[basis ^ bit];
                            auto zero = state[basis], one = other;
                            state[basis] = (zero + one) / std::sqrt(2.0);
                            other = (zero - one) / std::sqrt(2.0);
                        }
                    }
                }
                wires[operation.getResult(0)] = lanes;
            }
        }
    }
    return matrix;
}

} // namespace

TEST_CASE("Affine phase lookups borrow complete dense tuples")
{
    Fixture fixture;
    auto module = fixture.circuit(R"(
      %a, %b = "quantum.split"(%q) : (!quantum.qubit<2>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
      %r = "quantum.merge"(%a, %b) : (!quantum.qubit<1>, !quantum.qubit<1>) -> !quantum.qubit<2>
      "qpu.return"(%r) : (!quantum.qubit<2>) -> ()
    )");
    auto circuit = firstCircuit(*module);
    auto split =
        *circuit.getBody().front().getOps<mlir::quantum::SplitOp>().begin();
    AffinePhaseAnalysis analysis(circuit);
    CHECK(analysis.getStateAfter(split) == nullptr);
    REQUIRE(mlir::succeeded(analysis.analyze()));
    auto &block = circuit.getBody().front();
    auto* state = analysis.getStateAfter(split);
    REQUIRE(state);
    auto* entry = analysis.getEntryState(&block);
    REQUIRE(entry);
    auto* input = entry->lookup(block.getArgument(0));
    REQUIRE(input);
    CHECK(state->lookup(split.getResult()[0])->lanes[0] == input->lanes[0]);
    CHECK(state->lookup(split.getResult()[1])->lanes[0] == input->lanes[1]);
    CHECK(mlir::succeeded(analysis.analyze()));
    CHECK(analysis.getStateAfter(split) == state);
}

TEST_CASE(
    "Affine phase proofs use joint contexts without identifying predicates")
{
    Fixture fixture;
    auto module = fixture.circuit(R"(
      %r0 = "quantum.Rz"(%q, %alpha) : (!quantum.qubit<2>, f64) -> !quantum.qubit<2>
      %h = "quantum.H"(%r0) : (!quantum.qubit<2>) -> !quantum.qubit<2>
      %r1 = "quantum.Rz"(%h, %beta) : (!quantum.qubit<2>, f64) -> !quantum.qubit<2>
      "qpu.return"(%r1) : (!quantum.qubit<2>) -> ()
    )");
    auto before = print(*module);
    auto circuit = firstCircuit(*module);
    AffinePhaseAnalysis analysis(circuit);
    auto result = checked(analysis.collectPhaseCandidates());
    REQUIRE(result.size() == 2);
    const auto &left = result[0], &right = result[1];
    auto signature = left.context->getSignature();
    auto equal = checked(
        GF2AffineRelation::fromEquations(
            signature,
            {checked(left.predicates[0]->xorWith(*right.predicates[0])),
             checked(left.predicates[1]->xorWith(*right.predicates[1]))}));
    CHECK(
        checked(provePhasePredicatesEqual(left, right, &equal))
        == PredicateProof::Proven);
    CHECK(
        checked(provePhasePredicatesEqual(left, right))
        == PredicateProof::NotProven);
    CHECK(left.predicates[0] != right.predicates[0]);
    auto bottom = GF2AffineRelation::bottom(signature);
    CHECK(
        checked(provePhasePredicatesEqual(left, right, &bottom))
        == PredicateProof::Unreachable);
    AffinePhaseAnalysis other(circuit);
    auto foreign = checked(other.collectPhaseCandidates());
    CHECK(llvm::failed(provePhasePredicatesEqual(left, foreign[0])));
    CHECK(print(*module) == before);
}

TEST_CASE("Affine phase solver releases borrowed predicates at owner teardown")
{
    Fixture fixture;
    auto module = fixture.circuit(R"(
      %t = "quantum.T"(%q) : (!quantum.qubit<2>) -> !quantum.qubit<2>
      %h = "quantum.H"(%t) : (!quantum.qubit<2>) -> !quantum.qubit<2>
      %s = "quantum.S"(%h) : (!quantum.qubit<2>) -> !quantum.qubit<2>
      "qpu.return"(%s) : (!quantum.qubit<2>) -> ()
    )");
    std::weak_ptr<const mlir::quantum::gf2::AffineExpr> entry, hadamard;
    {
        AffinePhaseAnalysis analysis(firstCircuit(*module));
        auto result = checked(analysis.collectPhaseCandidates());
        REQUIRE(result.size() == 2);
        entry = result[0].predicates[0];
        hadamard = result[1].predicates[0];
        CHECK_FALSE(entry.expired());
        CHECK_FALSE(hadamard.expired());
    }
    CHECK(entry.expired());
    CHECK(hadamard.expired());
}

TEST_CASE("Affine Rz merge invalidates managed facts only when IR changes")
{
    Fixture fixture;
    for (bool merge : {false, true}) {
        auto module = fixture.circuit(
            merge ? R"(
          %r0 = "quantum.Rz"(%q, %alpha) : (!quantum.qubit<2>, f64) -> !quantum.qubit<2>
          %r = "quantum.Rz"(%r0, %beta) : (!quantum.qubit<2>, f64) -> !quantum.qubit<2>
          "qpu.return"(%r) : (!quantum.qubit<2>) -> ()
        )"
                  : R"(
          %r = "quantum.Rz"(%q, %alpha) : (!quantum.qubit<2>, f64) -> !quantum.qubit<2>
          "qpu.return"(%r) : (!quantum.qubit<2>) -> ()
        )");
        std::vector<bool> cached;
        mlir::PassManager manager(&fixture.context);
        manager.addPass(std::make_unique<ObserveAnalysis>(&cached));
        manager.addPass(mlir::quantum::createAffinePhaseMergePass());
        manager.addPass(std::make_unique<ObserveAnalysis>(&cached));
        REQUIRE(mlir::succeeded(manager.run(*module)));
        REQUIRE(cached.size() == 2);
        CHECK_FALSE(cached[0]);
        CHECK(cached[1] == !merge);
    }
}

TEST_CASE("Affine Rz merge leaves a failed circuit unchanged")
{
    Fixture fixture;
    auto module = fixture.circuit(R"(
      %r0 = "quantum.Rz"(%q, %alpha) : (!quantum.qubit<2>, f64) -> !quantum.qubit<2>
      %r1 = "quantum.Rz"(%r0, %beta) : (!quantum.qubit<2>, f64) -> !quantum.qubit<2>
      %z = "quantum.Z"(%r1) : (!quantum.qubit<2>) -> !quantum.qubit<2>
      "qpu.return"(%z) : (!quantum.qubit<2>) -> ()
    )");
    auto before = print(*module);
    unsigned diagnostics = 0;
    mlir::ScopedDiagnosticHandler handler(
        &fixture.context,
        [&](mlir::Diagnostic &) {
            ++diagnostics;
            return mlir::success();
        });
    auto circuit = firstCircuit(*module);
    AffinePhaseAnalysis analysis(circuit);
    CHECK(mlir::failed(analysis.analyze()));
    REQUIRE(analysis.getFailure());
    CHECK(mlir::isa<mlir::quantum::ZOp>(analysis.getFailure()->operation));
    CHECK_FALSE(analysis.getFailure()->reason.empty());
    auto firstFailure = *analysis.getFailure();
    CHECK(mlir::failed(analysis.analyze()));
    CHECK(analysis.getEntryState(&circuit.getBody().front()) == nullptr);
    CHECK(mlir::failed(analysis.collectPhaseCandidates()));
    CHECK(analysis.getFailure()->operation == firstFailure.operation);
    CHECK(analysis.getFailure()->reason == firstFailure.reason);
    CHECK(diagnostics == 0);
    mlir::PassManager manager(&fixture.context);
    manager.addPass(mlir::quantum::createAffinePhaseMergePass());
    CHECK(mlir::failed(manager.run(*module)));
    CHECK(diagnostics > 0);
    CHECK(print(*module) == before);
}

TEST_CASE(
    "Affine Rz merge preserves amplitudes and scalar phase through wire "
    "exchange")
{
    Fixture fixture;
    auto module = fixture.circuit(R"(
      %a, %b = "quantum.split"(%q) : (!quantum.qubit<2>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
      %h = "quantum.H"(%a) : (!quantum.qubit<1>) -> !quantum.qubit<1>
      %r0 = "quantum.Rz"(%b, %alpha) : (!quantum.qubit<1>, f64) -> !quantum.qubit<1>
      %c0, %t0 = "quantum.CNOT"(%h, %r0) : (!quantum.qubit<1>, !quantum.qubit<1>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
      %c1, %t1 = "quantum.CNOT"(%t0, %c0) : (!quantum.qubit<1>, !quantum.qubit<1>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
      %c2, %t2 = "quantum.CNOT"(%t1, %c1) : (!quantum.qubit<1>, !quantum.qubit<1>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
      %r1 = "quantum.Rz"(%c2, %beta) : (!quantum.qubit<1>, f64) -> !quantum.qubit<1>
      %r = "quantum.merge"(%r1, %t2) : (!quantum.qubit<1>, !quantum.qubit<1>) -> !quantum.qubit<2>
      "qpu.return"(%r) : (!quantum.qubit<2>) -> ()
    )");
    auto circuit = firstCircuit(*module);
    auto expected = unitary(circuit);
    mlir::PassManager manager(&fixture.context);
    manager.addPass(mlir::quantum::createAffinePhaseMergePass());
    REQUIRE(mlir::succeeded(manager.run(*module)));
    REQUIRE(mlir::succeeded(mlir::verify(*module)));
    CHECK(
        llvm::range_size(
            circuit.getBody().front().getOps<mlir::quantum::RzOp>())
        == 1);
    auto actual = unitary(circuit);
    REQUIRE(actual.size() == expected.size());
    bool equal = true;
    for (size_t i = 0; i < expected.size(); ++i)
        equal &= std::abs(expected[i] - actual[i]) < 1e-12;
    CHECK(equal);
}

TEST_CASE("Affine if summaries preserve joint parity and historical predicates")
{
    Fixture fixture;
    bool knownTrue = false;
    bool knownFalse = false;
    bool independent = false;
    bool nested = false;
    SUBCASE("Unknown guard joins both arms") {}
    SUBCASE("A constant guard selects the identity arm") { knownTrue = true; }
    SUBCASE("A false guard selects the exchange arm") { knownFalse = true; }
    SUBCASE("Arm-local H results are independent") { independent = true; }
    SUBCASE("A caller-known guard does not specialize a nested formal summary")
    {
        knownTrue = true;
        nested = true;
    }
    auto condition = knownTrue    ? "arith.constant true"
                     : knownFalse ? "arith.constant false"
                                  : "arith.cmpf ogt, %alpha, %beta : f64";
    auto alternate = independent ? R"mlir(
        %a3 = "quantum.H"(%a) : (!quantum.qubit<1>) -> !quantum.qubit<1>
        %b3 = "quantum.H"(%b) : (!quantum.qubit<1>) -> !quantum.qubit<1>
)mlir"
                                 : R"mlir(
        %a1, %b1 = "quantum.CNOT"(%a, %b) : (!quantum.qubit<1>, !quantum.qubit<1>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
        %b2, %a2 = "quantum.CNOT"(%b1, %a1) : (!quantum.qubit<1>, !quantum.qubit<1>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
        %a3, %b3 = "quantum.CNOT"(%a2, %b2) : (!quantum.qubit<1>, !quantum.qubit<1>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
)mlir";
    std::string thenBody =
        independent
            ? std::string(alternate)
                  + "scf.yield %a3, %b3 : !quantum.qubit<1>, "
                    "!quantum.qubit<1>\n"
            : "scf.yield %a, %b : !quantum.qubit<1>, !quantum.qubit<1>\n";
    if (nested)
        thenBody = R"mlir(
        %inner:2 = scf.if %cond -> (!quantum.qubit<1>, !quantum.qubit<1>) {
          scf.yield %a, %b : !quantum.qubit<1>, !quantum.qubit<1>
        } else {
          scf.yield %b, %a : !quantum.qubit<1>, !quantum.qubit<1>
        }
        scf.yield %inner#0, %inner#1 : !quantum.qubit<1>, !quantum.qubit<1>
)mlir";
    std::string body = std::string("%cond = ") + condition + R"mlir(
      %a, %b = "quantum.split"(%q) : (!quantum.qubit<2>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
      %out:2 = scf.if %cond -> (!quantum.qubit<1>, !quantum.qubit<1>) {
)mlir" + thenBody + R"mlir(
      } else {
)mlir" + alternate + R"mlir(
        scf.yield %a3, %b3 : !quantum.qubit<1>, !quantum.qubit<1>
      }
      %r0 = "quantum.Rz"(%out#0, %alpha) : (!quantum.qubit<1>, f64) -> !quantum.qubit<1>
      %r1 = "quantum.Rz"(%out#1, %beta) : (!quantum.qubit<1>, f64) -> !quantum.qubit<1>
      %result = "quantum.merge"(%r0, %r1) : (!quantum.qubit<1>, !quantum.qubit<1>) -> !quantum.qubit<2>
      "qpu.return"(%result) : (!quantum.qubit<2>) -> ()
    )mlir";
    auto module = fixture.circuit(body);
    auto circuit = firstCircuit(*module);
    auto original = print(circuit);
    AffinePhaseAnalysis analysis(circuit);
    REQUIRE(mlir::succeeded(analysis.analyze()));
    auto candidates = checked(analysis.collectPhaseCandidates());
    REQUIRE(candidates.size() == 2);
    const auto &relation = *candidates.front().context;
    auto &block = circuit.getBody().front();
    auto* entry = analysis.getEntryState(&block);
    REQUIRE(entry);
    auto inputs = entry->lookup(block.getArgument(0))->lanes;
    auto conditional =
        *circuit.getBody().front().getOps<mlir::scf::IfOp>().begin();
    auto armValue = conditional.getElseRegion().front().front().getResult(0);
    auto* formalState = analysis.getStateAfter(armValue.getDefiningOp());
    REQUIRE(formalState);
    const auto &formal = formalState->lookup(armValue)->lanes;
    auto &thenBlock = conditional.getThenRegion().front();
    auto split = *block.getOps<mlir::quantum::SplitOp>().begin();
    auto* capture = analysis.lookup(split.getResult()[0], thenBlock);
    REQUIRE(capture);
    CHECK_FALSE(
        capture->lanes[0]->getEnvironment() == inputs[0]->getEnvironment());
    // Even a caller-dead arm keeps its independently seeded coordinates.
    CHECK_FALSE(
        formal.front()->getEnvironment() == inputs.front()->getEnvironment());
    auto outputParity = checked(
        candidates[0].predicates[0]->xorWith(*candidates[1].predicates[0]));
    auto inputParity = checked(inputs[0]->xorWith(*inputs[1]));
    CHECK(
        checked(relation.proveEqual(outputParity, inputParity))
        == (independent ? PredicateProof::NotProven : PredicateProof::Proven));
    CHECK(
        checked(relation.proveEqual(*candidates[0].predicates[0], *inputs[0]))
        == (knownTrue && !nested ? PredicateProof::Proven
                                 : PredicateProof::NotProven));
    CHECK(
        checked(relation.proveEqual(*candidates[0].predicates[0], *inputs[1]))
        == (knownFalse ? PredicateProof::Proven : PredicateProof::NotProven));
    CHECK(
        checked(provePhasePredicatesEqual(candidates[0], candidates[1]))
        == PredicateProof::NotProven);
    CHECK(print(circuit) == original);
}

TEST_CASE("Affine support interfaces preserve fresh origins and joint outputs")
{
    Fixture fixture;
    auto module = fixture.circuit(R"mlir(
      %a, %b = "quantum.split"(%q) : (!quantum.qubit<2>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
      %h = "quantum.H"(%a) : (!quantum.qubit<1>) -> !quantum.qubit<1>
      %c, %t = "quantum.CNOT"(%h, %b) : (!quantum.qubit<1>, !quantum.qubit<1>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
      %r = "quantum.merge"(%c, %t) : (!quantum.qubit<1>, !quantum.qubit<1>) -> !quantum.qubit<2>
      "qpu.return"(%r) : (!quantum.qubit<2>) -> ()
    )mlir");
    auto &block = firstCircuit(*module).getBody().front();
    auto h = mlir::cast<mlir::quantum::InferAffineSupportInterface>(
        (*block.getOps<mlir::quantum::HOp>().begin()).getOperation());
    auto cnot = mlir::cast<mlir::quantum::InferAffineSupportInterface>(
        (*block.getOps<mlir::quantum::CNOTOp>().begin()).getOperation());
    CHECK(h.getFreshQuantumResultIndices() == llvm::ArrayRef<unsigned>({0}));
    CHECK(cnot.getFreshQuantumResultIndices().empty());
    mlir::quantum::gf2::SymbolEnvironment environment;
    for (unsigned i = 0; i < 3; ++i) environment.addSymbol();
    auto a = checked(mlir::quantum::gf2::AffineExpr::variable(environment, 0));
    auto b = checked(mlir::quantum::gf2::AffineExpr::variable(environment, 1));
    auto fresh =
        checked(mlir::quantum::gf2::AffineExpr::variable(environment, 2));
    auto first = checked(h.inferAffineSupport(environment, {{a}}, {{fresh}}));
    auto repeated =
        checked(h.inferAffineSupport(environment, {{a}}, {{fresh}}));
    REQUIRE(first.size() == 1);
    CHECK(first == repeated);
    CHECK(first[0] == mlir::quantum::AffineSupportTuple{fresh});
    auto pair =
        checked(cnot.inferAffineSupport(environment, {first[0], {b}}, {}));
    REQUIRE(pair.size() == 2);
    CHECK(pair[0] == first[0]);
    CHECK(
        pair[1]
        == mlir::quantum::AffineSupportTuple{checked(fresh.xorWith(b))});
    CHECK(environment.getNumSymbols() == 3);
}

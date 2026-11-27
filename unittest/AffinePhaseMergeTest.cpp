/// Tests phase rewrites against independent small matrices.

#include "quantum-mlir/Dialect/Quantum/Analysis/AffinePhaseAnalysis.h"
#include "quantum-mlir/Dialect/Quantum/IR/QuantumOps.h"
#include "quantum-mlir/Dialect/Quantum/Transforms/Passes.h"

#include <cmath>
#include <complex>
#include <doctest/doctest.h>
#include <llvm/ADT/DenseMap.h>
#include <llvm/ADT/STLExtras.h>
#include <mlir/Dialect/Arith/IR/Arith.h>
#include <mlir/Dialect/SCF/IR/SCF.h>
#include <mlir/IR/BuiltinOps.h>
#include <mlir/IR/Verifier.h>
#include <mlir/Parser/Parser.h>
#include <mlir/Pass/PassManager.h>
#include <string>
#include <utility>
#include <vector>

namespace {

using mlir::quantum::AffinePhaseAnalysis;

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

/// Small unitary oracle, independent of affine predicates and transfers.
std::vector<std::complex<double>>
unitary(mlir::qpu::CircuitOp circuit, bool reverseAngles = false)
{
    auto &block = circuit.getBody().front();
    llvm::DenseMap<mlir::Value, llvm::SmallVector<size_t>> wires;
    llvm::DenseMap<mlir::Value, double> scalars;
    size_t width = 0, angle = 0;
    double samples[] = {0.37, -0.81, 1.13};
    if (reverseAngles) std::swap(samples[0], samples[1]);
    for (auto argument : block.getArguments()) {
        if (auto type =
                mlir::dyn_cast<mlir::quantum::QubitType>(argument.getType())) {
            auto &lanes = wires[argument];
            for (int64_t i = 0; i < type.getSize(); ++i)
                lanes.push_back(width++);
        } else {
            REQUIRE(angle < 3);
            scalars[argument] = samples[angle++];
        }
    }
    REQUIRE(width <= 3);
    size_t dimension = size_t(1) << width;
    std::vector<std::complex<double>> matrix(dimension * dimension);
    for (size_t input = 0; input < dimension; ++input) {
        std::vector<std::complex<double>> state(dimension);
        state[input] = 1;
        auto execute =
            [&](auto &execute,
                mlir::Block &body) -> llvm::SmallVector<mlir::Value> {
            for (auto &operation : body) {
                if (auto constant =
                        mlir::dyn_cast<mlir::arith::ConstantOp>(operation)) {
                    if (auto value = mlir::dyn_cast<mlir::FloatAttr>(
                            constant.getValue()))
                        scalars[constant.getResult()] =
                            value.getValueAsDouble();
                    else
                        scalars[constant.getResult()] =
                            mlir::cast<mlir::IntegerAttr>(constant.getValue())
                                .getInt();
                } else if (
                    auto add = mlir::dyn_cast<mlir::arith::AddFOp>(operation)) {
                    scalars[add.getResult()] =
                        scalars.at(add.getLhs()) + scalars.at(add.getRhs());
                } else if (
                    auto sub = mlir::dyn_cast<mlir::arith::SubFOp>(operation)) {
                    scalars[sub.getResult()] =
                        scalars.at(sub.getLhs()) - scalars.at(sub.getRhs());
                } else if (
                    auto cmp = mlir::dyn_cast<mlir::arith::CmpFOp>(operation)) {
                    REQUIRE(
                        cmp.getPredicate() == mlir::arith::CmpFPredicate::OGT);
                    scalars[cmp.getResult()] =
                        scalars.at(cmp.getLhs()) > scalars.at(cmp.getRhs());
                } else if (
                    auto conditional =
                        mlir::dyn_cast<mlir::scf::IfOp>(operation)) {
                    auto &region = scalars.at(conditional.getCondition()) != 0
                                       ? conditional.getThenRegion()
                                       : conditional.getElseRegion();
                    llvm::SmallVector<mlir::Value> yielded;
                    if (!region.empty())
                        yielded = execute(execute, region.front());
                    REQUIRE(yielded.size() == conditional.getNumResults());
                    for (auto [result, value] :
                         llvm::zip_equal(conditional.getResults(), yielded))
                        if (mlir::isa<mlir::quantum::QubitType>(
                                result.getType())) {
                            auto lanes = wires.at(value);
                            wires[result] = std::move(lanes);
                        } else
                            scalars[result] = scalars.at(value);
                } else if (
                    auto split =
                        mlir::dyn_cast<mlir::quantum::SplitOp>(operation)) {
                    auto incoming = wires.at(split.getInput());
                    size_t offset = 0;
                    for (auto result : split.getResult()) {
                        size_t count = mlir::cast<mlir::quantum::QubitType>(
                                           result.getType())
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
                        llvm::append_range(lanes, wires.at(operand));
                } else if (
                    auto cnot =
                        mlir::dyn_cast<mlir::quantum::CNOTOp>(operation)) {
                    auto control = wires.at(cnot.getInput());
                    auto target = wires.at(cnot.getTarget());
                    for (auto [c, t] : llvm::zip_equal(control, target))
                        for (size_t basis = 0; basis < dimension; ++basis)
                            if (((basis >> c) & 1) && !((basis >> t) & 1))
                                std::swap(
                                    state[basis],
                                    state[basis ^ (size_t(1) << t)]);
                    wires[cnot.getControlOut()] = control;
                    wires[cnot.getTargetOut()] = target;
                } else if (
                    auto swap =
                        mlir::dyn_cast<mlir::quantum::SWAPOp>(operation)) {
                    auto lhs = wires.at(swap.getLhs());
                    auto rhs = wires.at(swap.getRhs());
                    wires[swap.getResultLhs()] = std::move(rhs);
                    wires[swap.getResultRhs()] = std::move(lhs);
                } else if (
                    mlir::isa<mlir::qpu::ReturnOp, mlir::scf::YieldOp>(
                        operation)) {
                    return llvm::SmallVector<mlir::Value>(
                        operation.getOperands());
                } else {
                    REQUIRE(
                        mlir::isa<
                            mlir::quantum::XOp,
                            mlir::quantum::HOp,
                            mlir::quantum::RzOp,
                            mlir::quantum::TOp,
                            mlir::quantum::TdgOp,
                            mlir::quantum::SOp,
                            mlir::quantum::SdgOp>(operation));
                    auto lanes = wires.at(operation.getOperand(0));
                    for (size_t wire : lanes) {
                        size_t bit = size_t(1) << wire;
                        for (size_t basis = 0; basis < dimension; ++basis) {
                            if (mlir::isa<mlir::quantum::RzOp>(operation)) {
                                double theta =
                                    scalars.at(operation.getOperand(1));
                                state[basis] *= std::polar(
                                    1.0,
                                    theta * ((basis & bit) ? 0.5 : -0.5));
                            } else if (
                                mlir::isa<
                                    mlir::quantum::TOp,
                                    mlir::quantum::TdgOp,
                                    mlir::quantum::SOp,
                                    mlir::quantum::SdgOp>(operation)) {
                                double theta =
                                    std::acos(-1.0)
                                    * (mlir::isa<
                                           mlir::quantum::TOp,
                                           mlir::quantum::TdgOp>(operation)
                                           ? 0.25
                                           : 0.5);
                                if (mlir::isa<
                                        mlir::quantum::TdgOp,
                                        mlir::quantum::SdgOp>(operation))
                                    theta = -theta;
                                if (basis & bit)
                                    state[basis] *= std::polar(1.0, theta);
                            } else if (!(basis & bit)) {
                                auto &other = state[basis ^ bit];
                                if (mlir::isa<mlir::quantum::XOp>(operation))
                                    std::swap(state[basis], other);
                                else {
                                    auto zero = state[basis], one = other;
                                    state[basis] =
                                        (zero + one) / std::sqrt(2.0);
                                    other = (zero - one) / std::sqrt(2.0);
                                }
                            }
                        }
                    }
                    wires[operation.getResult(0)] = lanes;
                }
            }
            FAIL("Missing terminator in unitary oracle");
            return {};
        };
        auto returned = execute(execute, block);
        llvm::SmallVector<size_t> outputs;
        for (auto value : returned)
            llvm::append_range(outputs, wires.at(value));
        REQUIRE(outputs.size() == width);
        for (size_t basis = 0; basis < dimension; ++basis) {
            size_t output = 0;
            for (auto [lane, wire] : llvm::enumerate(outputs))
                output |= ((basis >> wire) & 1) << lane;
            matrix[input * dimension + output] = state[basis];
        }
    }
    return matrix;
}

} // namespace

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

TEST_CASE("Native affine folding preserves exact phase identities on registers")
{
    Fixture fixture;
    for (int exponent = -8; exponent <= 8; ++exponent) {
        std::string body;
        std::string value = "%q";
        for (int i = 0; i < std::abs(exponent); ++i) {
            auto result = "%g" + std::to_string(i);
            body += result + " = \"quantum." + (exponent < 0 ? "Tdg" : "T")
                    + "\"(" + value
                    + ") : (!quantum.qubit<2>) -> !quantum.qubit<2>\n";
            value = result;
        }
        body += "\"qpu.return\"(" + value + ") : (!quantum.qubit<2>) -> ()";
        auto module = fixture.circuit(body);
        auto circuit = firstCircuit(*module);
        auto expected = unitary(circuit);
        mlir::AffinePhaseMergeOptions options;
        options.target = "t";
        mlir::PassManager manager(&fixture.context);
        manager.addPass(mlir::quantum::createAffinePhaseMergePass(options));
        REQUIRE(mlir::succeeded(manager.run(*module)));
        REQUIRE(mlir::succeeded(mlir::verify(*module)));
        auto actual = unitary(circuit);
        bool equal = true;
        for (size_t i = 0; i < expected.size(); ++i)
            equal &= std::abs(expected[i] - actual[i]) < 1e-12;
        CHECK(equal);
        CHECK(
            llvm::count_if(
                circuit.getBody().front(),
                [](mlir::Operation &op) {
                    return mlir::isa<mlir::quantum::TOp, mlir::quantum::TdgOp>(
                        op);
                })
            <= 1);
        AffinePhaseAnalysis analysis(circuit);
        CHECK(mlir::succeeded(analysis.analyze()));
    }
}

TEST_CASE("Affine phase transport preserves both nested conditional outcomes")
{
    Fixture fixture;
    for (bool native : {false, true}) {
        std::string body = R"mlir(
          %a, %b = "quantum.split"(%q) : (!quantum.qubit<2>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
          %cond = arith.cmpf ogt, %alpha, %beta : f64
)mlir";
        body += native ? "%first = \"quantum.T\"(%a) : (!quantum.qubit<1>) -> "
                         "!quantum.qubit<1>\n"
                       : "%first = \"quantum.Rz\"(%a, %alpha) : "
                         "(!quantum.qubit<1>, f64) -> !quantum.qubit<1>\n";
        body += R"mlir(
          %out:2 = scf.if %cond -> (!quantum.qubit<1>, !quantum.qubit<1>) {
            %inner:2 = scf.if %cond -> (!quantum.qubit<1>, !quantum.qubit<1>) {
              %c, %t = "quantum.CNOT"(%first, %b) : (!quantum.qubit<1>, !quantum.qubit<1>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
              scf.yield %c, %t : !quantum.qubit<1>, !quantum.qubit<1>
            } else {
              scf.yield %first, %b : !quantum.qubit<1>, !quantum.qubit<1>
            }
            scf.yield %inner#0, %inner#1 : !quantum.qubit<1>, !quantum.qubit<1>
          } else {
            %c, %t = "quantum.CNOT"(%first, %b) : (!quantum.qubit<1>, !quantum.qubit<1>) -> (!quantum.qubit<1>, !quantum.qubit<1>)
            scf.yield %c, %t : !quantum.qubit<1>, !quantum.qubit<1>
          }
)mlir";
        body += native ? "%last = \"quantum.Tdg\"(%out#0) : "
                         "(!quantum.qubit<1>) -> !quantum.qubit<1>\n"
                       : "%last = \"quantum.Rz\"(%out#0, %beta) : "
                         "(!quantum.qubit<1>, f64) -> !quantum.qubit<1>\n";
        body += R"mlir(
          %r = "quantum.merge"(%last, %out#1) : (!quantum.qubit<1>, !quantum.qubit<1>) -> !quantum.qubit<2>
          "qpu.return"(%r) : (!quantum.qubit<2>) -> ()
)mlir";
        auto module = fixture.circuit(body);
        auto circuit = firstCircuit(*module);
        auto expectedTrue = unitary(circuit);
        auto expectedFalse = unitary(circuit, true);
        mlir::AffinePhaseMergeOptions options;
        options.target = native ? "t" : "rz";
        mlir::PassManager manager(&fixture.context);
        manager.addPass(mlir::quantum::createAffinePhaseMergePass(options));
        REQUIRE(mlir::succeeded(manager.run(*module)));
        REQUIRE(mlir::succeeded(mlir::verify(*module)));
        for (bool condition : {false, true}) {
            auto actual = unitary(circuit, condition);
            const auto &expected = condition ? expectedFalse : expectedTrue;
            bool equal = true;
            for (size_t i = 0; i < expected.size(); ++i)
                equal &= std::abs(expected[i] - actual[i]) < 1e-12;
            CHECK(equal);
        }
        CHECK(
            llvm::count_if(
                circuit.getBody().front(),
                [](mlir::Operation &op) {
                    return mlir::isa<
                        mlir::quantum::RzOp,
                        mlir::quantum::TOp,
                        mlir::quantum::TdgOp>(op);
                })
            == (native ? 0 : 1));
    }
}

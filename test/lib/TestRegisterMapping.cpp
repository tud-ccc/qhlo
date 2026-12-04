/// Prints ordered logical lanes, independently of segment normalization.

#include "quantum-mlir/Dialect/Quantum/Analysis/RegisterMappingAnalysis.h"

#include <llvm/Support/raw_ostream.h>
#include <mlir/Analysis/DataFlow/ConstantPropagationAnalysis.h>
#include <mlir/Analysis/DataFlow/DeadCodeAnalysis.h>
#include <mlir/IR/AsmState.h>
#include <mlir/IR/BuiltinOps.h>
#include <mlir/IR/SymbolTable.h>
#include <mlir/Pass/Pass.h>
#include <mlir/Pass/PassRegistry.h>

namespace {

void printOrigin(mlir::Value value, mlir::AsmState &state)
{
    auto &os = llvm::outs();
    if (auto argument = mlir::dyn_cast<mlir::BlockArgument>(value)) {
        auto* parent = argument.getOwner()->getParentOp();
        if (auto symbol = mlir::SymbolTable::getSymbolName(parent)) {
            os << '@' << symbol.getValue() << ".arg" << argument.getArgNumber();
            return;
        }
    } else if (
        auto id =
            value.getDefiningOp()->getAttrOfType<mlir::StringAttr>("test.id")) {
        os << id.getValue() << '#'
           << mlir::cast<mlir::OpResult>(value).getResultNumber();
        return;
    }
    value.printAsOperand(os, state);
}

struct TestRegisterMapping : mlir::PassWrapper<
                                 TestRegisterMapping,
                                 mlir::OperationPass<mlir::ModuleOp>> {
    MLIR_DEFINE_EXPLICIT_INTERNAL_INLINE_TYPE_ID(TestRegisterMapping)
    llvm::StringRef getArgument() const final
    { return "test-register-mapping"; }
    llvm::StringRef getDescription() const final
    { return "Print register mapping lanes for marked operations"; }

    void runOnOperation() override
    {
        auto module = getOperation();
        if (auto name = module->getAttrOfType<mlir::StringAttr>("test.case"))
            llvm::outs() << "case " << name.getValue() << '\n';
        mlir::Operation* root = module;
        if (auto symbol =
                module->getAttrOfType<mlir::StringAttr>("test.analysis_root")) {
            root = mlir::SymbolTable::lookupSymbolIn(module, symbol.getValue());
            if (!root) {
                module.emitOpError("missing test analysis root");
                return signalPassFailure();
            }
        }
        mlir::DataFlowSolver solver;
        solver.load<mlir::dataflow::DeadCodeAnalysis>();
        solver.load<mlir::dataflow::SparseConstantPropagation>();
        solver.load<mlir::quantum::dataflow::RegisterMappingAnalysis>();
        if (mlir::failed(solver.initializeAndRun(root)))
            return signalPassFailure();
        mlir::AsmState names(module);
        root->walk([&](mlir::Operation* op) {
            auto id = op->getAttrOfType<mlir::StringAttr>("test.id");
            if (!id) return;
            auto print = [&](mlir::Value value,
                             llvm::StringRef kind,
                             unsigned index) {
                llvm::outs() << id.getValue() << '.' << kind << index << " = ";
                auto* lattice = solver.lookupState<
                    mlir::quantum::dataflow::RegisterMappingLattice>(value);
                if (!lattice || lattice->getValue().isUninitialized()) {
                    llvm::outs() << "uninitialized\n";
                    return;
                }
                const auto &mapping = lattice->getValue();
                if (mapping.isUnknown()) {
                    llvm::outs() << "unknown\n";
                    return;
                }
                llvm::outs() << '[';
                bool first = true;
                for (const auto &segment : mapping.getMapping().getSegments())
                    for (uint64_t lane = 0; lane < segment.getSize(); ++lane) {
                        if (!first) llvm::outs() << ", ";
                        first = false;
                        printOrigin(segment.getOrigin(), names);
                        llvm::outs() << '[' << segment.getIndex(lane) << ']';
                    }
                llvm::outs() << "]\n";
            };
            for (auto [index, value] : llvm::enumerate(op->getOperands()))
                print(value, "operand", index);
            for (auto [index, value] : llvm::enumerate(op->getResults()))
                print(value, "result", index);
        });
        markAllAnalysesPreserved();
    }
};

} // namespace

void registerTestRegisterMappingPass()
{ mlir::PassRegistration<TestRegisterMapping>(); }

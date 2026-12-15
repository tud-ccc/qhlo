/// Lift mutable references directly to Quantum SSA state flow.
#include "quantum-mlir/Conversion/QILLRToQuantum/QILLRToQuantum.h"

#include "mlir/Dialect/Func/IR/FuncOps.h"
#include "mlir/Dialect/SCF/IR/SCF.h"
#include "mlir/Transforms/DialectConversion.h"
#include "quantum-mlir/Conversion/QILLRToQuantum/CallableBindingAnalysis.h"
#include "quantum-mlir/Conversion/QILLRToQuantum/StatePromotionModels.h"
#include "quantum-mlir/Dialect/QILLR/IR/QILLROps.h"
#include "quantum-mlir/Dialect/QPU/IR/QPUOps.h"
#include "quantum-mlir/Dialect/Quantum/IR/QuantumOps.h"
#include "quantum-mlir/Transforms/StatePromotion.h"

#include "llvm/ADT/STLExtras.h"

namespace mlir {
#define GEN_PASS_DEF_CONVERTQILLRTOQUANTUM
#include "quantum-mlir/Conversion/Passes.h.inc"
} // namespace mlir

namespace mlir {
namespace {

static bool isReference(Type type) { return isa<qillr::QRegType>(type); }

static bool hasClassicalSignature(FunctionType type)
{
    return llvm::none_of(type.getInputs(), isReference)
           && llvm::none_of(type.getResults(), isReference);
}

/// Source reference operations carry no remaining state effects after all their
/// consumers have been lifted. Legalize their users first to erase the DAG
/// without placeholder values, materialization casts, or dangling references.
template<typename Op>
struct EraseReferenceOp : OpConversionPattern<Op> {
    explicit EraseReferenceOp(MLIRContext* context)
            : OpConversionPattern<Op>(context)
    {
        // Nested views reuse this pattern. Each recursive step follows the
        // acyclic use graph toward a reference with no remaining users.
        this->setHasBoundedRewriteRecursion();
    }

    LogicalResult matchAndRewrite(
        Op op,
        typename Op::Adaptor,
        ConversionPatternRewriter &rewriter) const override
    {
        while (!op->use_empty()) {
            Operation* user = *op->getUsers().begin();
            if (failed(rewriter.legalize(user))) return failure();
            assert(!llvm::is_contained(op->getUsers(), user));
        }
        rewriter.eraseOp(op);
        return success();
    }
};

static bool hasLegalTypes(Operation* op)
{
    if (llvm::any_of(op->getOperandTypes(), isReference)
        || llvm::any_of(op->getResultTypes(), isReference))
        return false;
    for (Region &region : op->getRegions())
        for (Block &block : region)
            if (llvm::any_of(block.getArgumentTypes(), isReference))
                return false;
    if (auto function = dyn_cast<func::FuncOp>(op))
        return hasClassicalSignature(function.getFunctionType());
    if (auto circuit = dyn_cast<qpu::CircuitOp>(op))
        return hasClassicalSignature(circuit.getFunctionType());
    return !isa<UnrealizedConversionCastOp>(op);
}

struct ConvertQILLRToQuantumPass
        : impl::ConvertQILLRToQuantumBase<ConvertQILLRToQuantumPass> {
    void getDependentDialects(DialectRegistry &registry) const override
    {
        impl::ConvertQILLRToQuantumBase<
            ConvertQILLRToQuantumPass>::getDependentDialects(registry);
        qillr::registerStatePromotionModels(registry);
    }

    void runOnOperation() override
    {
        MLIRContext* context = &getContext();
        qillr::QuantumStatePromotionPolicy policy;
        state_promotion::StatePromotionDriver driver(policy);

        if (failed(getAnalysis<qillr::CallableBindingAnalysis>().check())) {
            signalPassFailure();
            return;
        }

        // Reject unsupported boundaries and unmodeled source operations before
        // ordered construction starts. This is support analysis, not an IR
        // plan.
        auto supported = getOperation()->walk([&](Operation* op) -> WalkResult {
            if (isa<state_promotion::StateRootOpInterface,
                    state_promotion::StateReferenceOpInterface,
                    state_promotion::StateAccessOpInterface,
                    state_promotion::StateRegionOpInterface,
                    qillr::ReturnOp,
                    qillr::YieldOp,
                    scf::YieldOp,
                    scf::ConditionOp>(op))
                return WalkResult::advance();
            if (isa_and_nonnull<qillr::QILLRDialect>(op->getDialect())
                || !hasLegalTypes(op)) {
                op->emitError(
                    "unsupported operation or boundary for QILLR state "
                    "promotion");
                return WalkResult::interrupt();
            }
            return WalkResult::advance();
        });
        if (supported.wasInterrupted()
            || failed(driver.analyze(getOperation()))) {
            signalPassFailure();
            return;
        }

        ConversionTarget target(*context);
        target.addIllegalDialect<qillr::QILLRDialect>();
        target.markUnknownOpDynamicallyLegal(hasLegalTypes);
        target.addDynamicallyLegalOp<qillr::AllocOp>([&](qillr::AllocOp op) {
            return driver.isPromoted(op.getResult());
        });
        target.addDynamicallyLegalOp<qillr::SubviewOp, qillr::ConcatOp>(
            [](Operation* op) {
                auto model =
                    cast<state_promotion::StateReferenceOpInterface>(op);
                return model.getPromotionUnsupportedReason().empty();
            });
        // Nested legalization can inspect an enclosing target region while its
        // body is still being built. Region models restore its local invariants
        // before the enclosing promotion pattern returns.
        target.addLegalOp<quantum::GateOp, quantum::CtrlOp>();
        target.addDynamicallyLegalOp<
            scf::IfOp,
            scf::ForOp,
            scf::WhileOp,
            scf::IndexSwitchOp>(
            [&](Operation* op) { return driver.isPromotedRegion(op); });
        RewritePatternSet patterns(context);
        driver.populatePatterns(patterns);
        ConversionConfig config;
        config.allowPatternRollback = false;
        config.foldingMode = DialectConversionFoldingMode::Never;
        if (failed(applyFullConversion(
                getOperation(),
                target,
                std::move(patterns),
                config))) {
            signalPassFailure();
            return;
        }

        // Region rewrites have already removed their source identities. Only
        // allocation/view DAGs outside converted regions remain. Remove them
        // through a strict conversion target; every emitted state operation is
        // already legal, and no QILLR producer can survive successful
        // completion.
        ConversionTarget cleanup(*context);
        cleanup.addIllegalDialect<qillr::QILLRDialect>();
        cleanup.markUnknownOpDynamicallyLegal(hasLegalTypes);
        RewritePatternSet erasers(context);
        erasers.add<
            EraseReferenceOp<qillr::AllocOp>,
            EraseReferenceOp<qillr::SubviewOp>,
            EraseReferenceOp<qillr::ConcatOp>>(context);
        if (failed(applyFullConversion(
                getOperation(),
                cleanup,
                std::move(erasers),
                config)))
            signalPassFailure();
    }
};
} // namespace

std::unique_ptr<Pass> createConvertQILLRToQuantumPass()
{ return std::make_unique<ConvertQILLRToQuantumPass>(); }

} // namespace mlir

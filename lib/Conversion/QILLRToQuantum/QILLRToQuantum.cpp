/// Lift mutable references directly to Quantum SSA state flow.
#include "quantum-mlir/Conversion/QILLRToQuantum/QILLRToQuantum.h"

#include "mlir/Dialect/SCF/IR/SCF.h"
#include "mlir/Transforms/DialectConversion.h"
#include "quantum-mlir/Conversion/QILLRToQuantum/CallableBindingAnalysis.h"
#include "quantum-mlir/Conversion/QILLRToQuantum/QuantumStatePromotionPolicy.h"
#include "quantum-mlir/Conversion/QILLRToQuantum/StatePromotionUtils.h"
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

/// Source reference operations carry no remaining state effects after all their
/// consumers have been lifted. Legalize their users first to erase the DAG
/// without placeholder values, materialization casts, or dangling references.
template<typename Interface>
struct EraseReferenceOp : OpInterfaceConversionPattern<Interface> {
    explicit EraseReferenceOp(MLIRContext* context)
            : OpInterfaceConversionPattern<Interface>(context)
    {
        // Nested views reuse this pattern. Each recursive step follows the
        // acyclic use graph toward a reference with no remaining users.
        this->setHasBoundedRewriteRecursion();
    }

    LogicalResult matchAndRewrite(
        Interface op,
        ArrayRef<Value>,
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

/// Lifts QILLR references to Quantum state flow after support analysis.
///
/// Callable proofs and lifetime checks precede ordered construction. A second,
/// strict conversion removes retained source identities and rejects surviving
/// QILLR operations. Failure leaves no usable converted module.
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
                    state_promotion::StateRegionOpInterface>(op)
                || (op->hasTrait<OpTrait::IsTerminator>()
                    && isa_and_nonnull<state_promotion::StateRegionOpInterface>(
                        op->getParentOp())))
                return WalkResult::advance();
            if (isa_and_nonnull<qillr::QILLRDialect>(op->getDialect())
                || !qillr::hasLegalStatePromotionTypes(op)) {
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
        target.addDynamicallyLegalDialect<qillr::QILLRDialect>(
            [&](Operation* op) {
                if (auto root =
                        dyn_cast<state_promotion::StateRootOpInterface>(op))
                    return driver.isPromoted(root.getStateRoot().reference);
                if (auto reference =
                        dyn_cast<state_promotion::StateReferenceOpInterface>(
                            op))
                    return reference.getPromotionUnsupportedReason().empty();
                return false;
            });
        target.markUnknownOpDynamicallyLegal([&](Operation* op) {
            if (isa<state_promotion::StateRegionOpInterface>(op))
                return driver.isPromotedRegion(op);
            return qillr::hasLegalStatePromotionTypes(op);
        });
        // Nested legalization can inspect an enclosing target region while its
        // body is still being built. Region models restore its local invariants
        // before the enclosing promotion pattern returns.
        target.addLegalOp<quantum::GateOp, quantum::CtrlOp>();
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
        cleanup.markUnknownOpDynamicallyLegal(
            qillr::hasLegalStatePromotionTypes);
        RewritePatternSet erasers(context);
        erasers.add<
            EraseReferenceOp<state_promotion::StateRootOpInterface>,
            EraseReferenceOp<state_promotion::StateReferenceOpInterface>>(
            context);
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

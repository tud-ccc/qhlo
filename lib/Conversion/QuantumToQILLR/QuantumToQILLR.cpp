/// Lowers Quantum value semantics to in-place QILLR register accesses.

#include "quantum-mlir/Conversion/QuantumToQILLR/QuantumToQILLR.h"

#include "quantum-mlir/Dialect/QILLR/IR/QILLROps.h"
#include "quantum-mlir/Dialect/QILLR/IR/QILLRTypes.h"
#include "quantum-mlir/Dialect/QPU/IR/QPUOps.h"
#include "quantum-mlir/Dialect/Quantum/Analysis/RegisterMappingAnalysis.h"
#include "quantum-mlir/Dialect/Quantum/IR/QuantumOps.h"

#include <cassert>
#include <llvm/ADT/DenseMap.h>
#include <llvm/ADT/STLExtras.h>
#include <llvm/ADT/SetVector.h>
#include <mlir/Analysis/DataFlow/ConstantPropagationAnalysis.h>
#include <mlir/Analysis/DataFlow/DeadCodeAnalysis.h>
#include <mlir/Dialect/Func/IR/FuncOps.h>
#include <mlir/Dialect/Func/Transforms/FuncConversions.h>
#include <mlir/Dialect/SCF/IR/SCF.h>
#include <mlir/Dialect/SCF/Transforms/Patterns.h>
#include <mlir/Dialect/Tensor/IR/Tensor.h>
#include <mlir/IR/IRMapping.h>
#include <mlir/Interfaces/ControlFlowInterfaces.h>
#include <mlir/Transforms/DialectConversion.h>
#include <mlir/Transforms/WalkPatternRewriteDriver.h>
#include <optional>
#include <utility>

namespace mlir {
#define GEN_PASS_DEF_CONVERTQUANTUMTOQILLR
#include "quantum-mlir/Conversion/Passes.h.inc"
} // namespace mlir

namespace mlir::quantum {
namespace {

/// Conversion may erase origins and change block argument types. Retain the
/// original mappings and their converted types for the lifetime of the pass.
class RegisterMappingInfo {
public:
    struct Entry {
        RegisterMapping mapping;
        SmallVector<Value> origins;
        SmallVector<Type> types;
    };

    LogicalResult initialize(Operation* root, DataFlowSolver &solver)
    {
        auto record = [&](Value value, Operation* owner) -> LogicalResult {
            if (!llvm::isa<QubitType>(value.getType())) return success();
            const auto* lattice =
                solver.lookupState<dataflow::RegisterMappingLattice>(value);
            if (!lattice || !lattice->getValue().isKnown())
                return owner->emitOpError(
                    "requires a known, path-independent register mapping");
            Entry entry;
            entry.mapping = lattice->getValue().getMapping();
            llvm::SetVector<Value> origins;
            for (const auto &segment : entry.mapping.getSegments())
                origins.insert(segment.getOrigin());
            for (Value origin : origins) {
                auto type = llvm::cast<QubitType>(origin.getType());
                entry.origins.push_back(origin);
                entry.types.push_back(
                    qillr::QRegType::get(type.getContext(), type.getSize()));
            }
            entries.try_emplace(value, std::move(entry));
            return success();
        };
        auto result = root->walk([&](Operation* op) -> WalkResult {
            for (Value value : op->getResults())
                if (failed(record(value, op))) return WalkResult::interrupt();
            for (Region &region : op->getRegions())
                for (Block &block : region)
                    for (BlockArgument argument : block.getArguments())
                        if (failed(record(argument, op)))
                            return WalkResult::interrupt();
            return WalkResult::advance();
        });
        return failure(result.wasInterrupted());
    }

    const Entry &get(Value value) const
    {
        auto found = entries.find(value);
        assert(found != entries.end() && "missing validated register mapping");
        return found->second;
    }

private:
    DenseMap<Value, Entry> entries;
};

class QILLRTypeConverter : public TypeConverter {
public:
    explicit QILLRTypeConverter(const RegisterMappingInfo &mappings)
    {
        addConversion([](Type type) { return type; });
        // Function signatures describe logical argument extents.
        addConversion([](QubitType type) {
            return qillr::QRegType::get(type.getContext(), type.getSize());
        });
        addConversion([](MeasurementType type) {
            return qillr::RRegType::get(type.getContext(), type.getSize());
        });
        // Structural SSA conversion carries roots; consumers materialize views.
        addConversion(
            [&mappings](
                Value value,
                SmallVectorImpl<Type> &types) -> std::optional<LogicalResult> {
                if (!llvm::isa<QubitType>(value.getType())) return std::nullopt;
                llvm::append_range(types, mappings.get(value).types);
                return success();
            });
    }
};

/// Merge regular runs for emission without changing analysis segment
/// boundaries.
static SmallVector<RegisterSegment>
coalesceSegments(const RegisterMapping &mapping)
{
    SmallVector<RegisterSegment> result;
    for (const auto &segment : mapping.getSegments()) {
        if (!result.empty()
            && result.back().getOrigin() == segment.getOrigin()) {
            auto &last = result.back();
            int64_t gap = segment.getStart() - last.getStop();
            int64_t stride = last.getSize() == 1 ? gap : last.getStride();
            if (stride != 0 && gap == stride
                && (segment.getSize() == 1 || segment.getStride() == stride)) {
                last = *RegisterSegment::get(
                    last.getOrigin(),
                    last.getStart(),
                    segment.getStop(),
                    stride);
                continue;
            }
        }
        result.push_back(segment);
    }
    return result;
}

/// Materialize one logical reference without changing allocation provenance.
static FailureOr<Value> materializeRegisterReference(
    Value value,
    ValueRange converted,
    const RegisterMappingInfo &mappings,
    ConversionPatternRewriter &rewriter)
{
    const auto &entry = mappings.get(value);
    if (entry.origins.size() != converted.size()) return failure();
    IRMapping roots;
    roots.map(entry.origins, converted);
    SmallVector<Value> pieces;
    for (const auto &segment : coalesceSegments(entry.mapping)) {
        Value root = roots.lookup(segment.getOrigin());
        auto type = llvm::cast<qillr::QRegType>(root.getType());
        if (segment.getStart() == 0 && segment.getStride() == 1
            && segment.getSize() == uint64_t(type.getSize())) {
            pieces.push_back(root);
        } else {
            pieces.push_back(
                qillr::SubviewOp::create(
                    rewriter,
                    value.getLoc(),
                    qillr::QRegType::get(
                        rewriter.getContext(),
                        segment.getSize()),
                    root,
                    rewriter.getI64IntegerAttr(segment.getStart()),
                    rewriter.getI64IntegerAttr(segment.getSize()),
                    rewriter.getI64IntegerAttr(segment.getStride())));
        }
    }
    if (pieces.size() == 1) return pieces.front();
    if (pieces.empty()) return failure();
    return qillr::ConcatOp::create(
               rewriter,
               value.getLoc(),
               qillr::QRegType::get(
                   rewriter.getContext(),
                   llvm::cast<QubitType>(value.getType()).getSize()),
               pieces)
        .getResult();
}

static FailureOr<SmallVector<SmallVector<Value>>> getResultReplacements(
    Operation* op,
    ArrayRef<ValueRange> converted,
    const RegisterMappingInfo &mappings,
    ValueRange convertedResults = {})
{
    IRMapping registers;
    for (auto [operand, values] :
         llvm::zip_equal(op->getOperands(), converted)) {
        if (!llvm::isa<QubitType>(operand.getType())) continue;
        const auto &origins = mappings.get(operand).origins;
        if (origins.size() != values.size()) return failure();
        for (auto [origin, reg] : llvm::zip_equal(origins, values))
            if (!registers.contains(origin)) registers.map(origin, reg);
    }
    SmallVector<SmallVector<Value>> replacements;
    for (auto [index, result] : llvm::enumerate(op->getResults())) {
        if (!llvm::isa<QubitType>(result.getType())) {
            if (index >= convertedResults.size()) return failure();
            replacements.push_back({convertedResults[index]});
            continue;
        }
        SmallVector<Value> values;
        for (Value origin : mappings.get(result).origins) {
            Value reg = registers.lookupOrNull(origin);
            if (!reg) return failure();
            values.push_back(reg);
        }
        replacements.push_back(std::move(values));
    }
    return replacements;
}

template<typename OpT>
class QuantumToQILLRPattern : public OpConversionPattern<OpT> {
public:
    QuantumToQILLRPattern(
        const TypeConverter &converter,
        const RegisterMappingInfo &mappings,
        MLIRContext* context)
            : OpConversionPattern<OpT>(converter, context),
              mappings(mappings)
    {}

protected:
    const RegisterMappingInfo &mappings;
};

struct AllocOpLowering : OpConversionPattern<AllocOp> {
    using OpConversionPattern::OpConversionPattern;
    LogicalResult matchAndRewrite(
        AllocOp op,
        OneToNOpAdaptor,
        ConversionPatternRewriter &rewriter) const override
    {
        rewriter.replaceOpWithNewOp<qillr::AllocOp>(
            op,
            qillr::QRegType::get(
                getContext(),
                op.getResult().getType().getSize()));
        return success();
    }
};

template<typename OpT>
struct ForwardingOpLowering : QuantumToQILLRPattern<OpT> {
    using QuantumToQILLRPattern<OpT>::QuantumToQILLRPattern;
    LogicalResult matchAndRewrite(
        OpT op,
        typename OpConversionPattern<OpT>::OneToNOpAdaptor adaptor,
        ConversionPatternRewriter &rewriter) const override
    {
        auto replacements =
            getResultReplacements(op, adaptor.getOperands(), this->mappings);
        if (failed(replacements))
            return rewriter.notifyMatchFailure(
                op,
                "cannot resolve backing registers");
        rewriter.replaceOpWithMultiple(op, *replacements);
        return success();
    }
};

template<typename SourceOp, typename TargetOp>
struct UnaryOpLowering : QuantumToQILLRPattern<SourceOp> {
    using QuantumToQILLRPattern<SourceOp>::QuantumToQILLRPattern;
    LogicalResult matchAndRewrite(
        SourceOp op,
        typename OpConversionPattern<SourceOp>::OneToNOpAdaptor adaptor,
        ConversionPatternRewriter &rewriter) const override
    {
        auto input = materializeRegisterReference(
            op.getInput(),
            adaptor.getInput(),
            this->mappings,
            rewriter);
        auto replacements =
            getResultReplacements(op, adaptor.getOperands(), this->mappings);
        if (failed(input) || failed(replacements))
            return rewriter.notifyMatchFailure(
                op,
                "cannot resolve register access");
        TargetOp::create(rewriter, op.getLoc(), *input);
        rewriter.replaceOpWithMultiple(op, *replacements);
        return success();
    }
};

struct DeallocOpLowering : QuantumToQILLRPattern<DeallocOp> {
    using QuantumToQILLRPattern::QuantumToQILLRPattern;
    LogicalResult matchAndRewrite(
        DeallocOp op,
        OneToNOpAdaptor adaptor,
        ConversionPatternRewriter &rewriter) const override
    {
        const auto &entry = mappings.get(op.getInput());
        if (entry.origins.size() != adaptor.getInput().size())
            return rewriter.notifyMatchFailure(
                op,
                "cannot resolve owning roots");
        // The lifetime contract requires complete allocations. Do not collect
        // independent partial releases or infer ownership here.
        for (Value root : adaptor.getInput())
            qillr::DeallocOp::create(rewriter, op.getLoc(), root);
        rewriter.eraseOp(op);
        return success();
    }
};

template<typename SourceOp, typename TargetOp>
struct RotationOpLowering : QuantumToQILLRPattern<SourceOp> {
    using QuantumToQILLRPattern<SourceOp>::QuantumToQILLRPattern;
    LogicalResult matchAndRewrite(
        SourceOp op,
        typename OpConversionPattern<SourceOp>::OneToNOpAdaptor adaptor,
        ConversionPatternRewriter &rewriter) const override
    {
        auto input = materializeRegisterReference(
            op.getInput(),
            adaptor.getInput(),
            this->mappings,
            rewriter);
        auto replacements =
            getResultReplacements(op, adaptor.getOperands(), this->mappings);
        if (failed(input) || failed(replacements))
            return rewriter.notifyMatchFailure(
                op,
                "cannot resolve register access");
        // Single-angle gates place their angle after the quantum input.
        Value angle = adaptor.getOperands()[1].front();
        TargetOp::create(rewriter, op.getLoc(), *input, angle);
        rewriter.replaceOpWithMultiple(op, *replacements);
        return success();
    }
};

template<typename SourceOp, typename TargetOp>
struct ControlledOpLowering : QuantumToQILLRPattern<SourceOp> {
    using QuantumToQILLRPattern<SourceOp>::QuantumToQILLRPattern;
    LogicalResult matchAndRewrite(
        SourceOp op,
        typename OpConversionPattern<SourceOp>::OneToNOpAdaptor adaptor,
        ConversionPatternRewriter &rewriter) const override
    {
        // CNOT names its control operand 'input'; CZ names it 'control'.
        auto control = materializeRegisterReference(
            op->getOperand(0),
            adaptor.getOperands()[0],
            this->mappings,
            rewriter);
        auto target = materializeRegisterReference(
            op.getTarget(),
            adaptor.getTarget(),
            this->mappings,
            rewriter);
        auto replacements =
            getResultReplacements(op, adaptor.getOperands(), this->mappings);
        if (failed(control) || failed(target) || failed(replacements))
            return rewriter.notifyMatchFailure(
                op,
                "cannot resolve controlled register accesses");
        TargetOp::create(rewriter, op.getLoc(), *control, *target);
        rewriter.replaceOpWithMultiple(op, *replacements);
        return success();
    }
};

template<typename SourceOp, typename TargetOp>
struct ControlledRotationOpLowering : QuantumToQILLRPattern<SourceOp> {
    using QuantumToQILLRPattern<SourceOp>::QuantumToQILLRPattern;
    LogicalResult matchAndRewrite(
        SourceOp op,
        typename OpConversionPattern<SourceOp>::OneToNOpAdaptor adaptor,
        ConversionPatternRewriter &rewriter) const override
    {
        auto control = materializeRegisterReference(
            op.getControl(),
            adaptor.getControl(),
            this->mappings,
            rewriter);
        auto target = materializeRegisterReference(
            op.getTarget(),
            adaptor.getTarget(),
            this->mappings,
            rewriter);
        auto replacements =
            getResultReplacements(op, adaptor.getOperands(), this->mappings);
        if (failed(control) || failed(target) || failed(replacements))
            return rewriter.notifyMatchFailure(
                op,
                "cannot resolve controlled register accesses");
        TargetOp::create(
            rewriter,
            op.getLoc(),
            *control,
            *target,
            adaptor.getAngle().front());
        rewriter.replaceOpWithMultiple(op, *replacements);
        return success();
    }
};

struct SwapOpLowering : QuantumToQILLRPattern<SWAPOp> {
    using QuantumToQILLRPattern::QuantumToQILLRPattern;
    LogicalResult matchAndRewrite(
        SWAPOp op,
        OneToNOpAdaptor adaptor,
        ConversionPatternRewriter &rewriter) const override
    {
        auto lhs = materializeRegisterReference(
            op.getLhs(),
            adaptor.getLhs(),
            mappings,
            rewriter);
        auto rhs = materializeRegisterReference(
            op.getRhs(),
            adaptor.getRhs(),
            mappings,
            rewriter);
        auto replacements =
            getResultReplacements(op, adaptor.getOperands(), mappings);
        if (failed(lhs) || failed(rhs) || failed(replacements))
            return rewriter.notifyMatchFailure(
                op,
                "cannot resolve swap register accesses");
        qillr::SwapOp::create(rewriter, op.getLoc(), *lhs, *rhs);
        rewriter.replaceOpWithMultiple(op, *replacements);
        return success();
    }
};

struct CSwapOpLowering : QuantumToQILLRPattern<CSWAPOp> {
    using QuantumToQILLRPattern::QuantumToQILLRPattern;
    LogicalResult matchAndRewrite(
        CSWAPOp op,
        OneToNOpAdaptor adaptor,
        ConversionPatternRewriter &rewriter) const override
    {
        auto control = materializeRegisterReference(
            op.getControl(),
            adaptor.getControl(),
            mappings,
            rewriter);
        auto lhs = materializeRegisterReference(
            op.getLhs(),
            adaptor.getLhs(),
            mappings,
            rewriter);
        auto rhs = materializeRegisterReference(
            op.getRhs(),
            adaptor.getRhs(),
            mappings,
            rewriter);
        auto replacements =
            getResultReplacements(op, adaptor.getOperands(), mappings);
        if (failed(control) || failed(lhs) || failed(rhs)
            || failed(replacements))
            return rewriter.notifyMatchFailure(
                op,
                "cannot resolve controlled swap register accesses");
        qillr::CSwapOp::create(rewriter, op.getLoc(), *control, *lhs, *rhs);
        rewriter.replaceOpWithMultiple(op, *replacements);
        return success();
    }
};

struct ToffoliOpLowering : QuantumToQILLRPattern<CCXOp> {
    using QuantumToQILLRPattern::QuantumToQILLRPattern;
    LogicalResult matchAndRewrite(
        CCXOp op,
        OneToNOpAdaptor adaptor,
        ConversionPatternRewriter &rewriter) const override
    {
        auto control1 = materializeRegisterReference(
            op.getControl1(),
            adaptor.getControl1(),
            mappings,
            rewriter);
        auto control2 = materializeRegisterReference(
            op.getControl2(),
            adaptor.getControl2(),
            mappings,
            rewriter);
        auto target = materializeRegisterReference(
            op.getTarget(),
            adaptor.getTarget(),
            mappings,
            rewriter);
        auto replacements =
            getResultReplacements(op, adaptor.getOperands(), mappings);
        if (failed(control1) || failed(control2) || failed(target)
            || failed(replacements))
            return rewriter.notifyMatchFailure(
                op,
                "cannot resolve Toffoli register accesses");
        qillr::CCXOp::create(
            rewriter,
            op.getLoc(),
            *control1,
            *control2,
            *target);
        rewriter.replaceOpWithMultiple(op, *replacements);
        return success();
    }
};

struct U2OpLowering : QuantumToQILLRPattern<U2Op> {
    using QuantumToQILLRPattern::QuantumToQILLRPattern;
    LogicalResult matchAndRewrite(
        U2Op op,
        OneToNOpAdaptor adaptor,
        ConversionPatternRewriter &rewriter) const override
    {
        auto input = materializeRegisterReference(
            op.getInput(),
            adaptor.getInput(),
            mappings,
            rewriter);
        auto replacements =
            getResultReplacements(op, adaptor.getOperands(), mappings);
        if (failed(input) || failed(replacements))
            return rewriter.notifyMatchFailure(
                op,
                "cannot resolve register access");
        qillr::U2Op::create(
            rewriter,
            op.getLoc(),
            *input,
            adaptor.getPhi().front(),
            adaptor.getLambda().front());
        rewriter.replaceOpWithMultiple(op, *replacements);
        return success();
    }
};

struct U3OpLowering : QuantumToQILLRPattern<U3Op> {
    using QuantumToQILLRPattern::QuantumToQILLRPattern;
    LogicalResult matchAndRewrite(
        U3Op op,
        OneToNOpAdaptor adaptor,
        ConversionPatternRewriter &rewriter) const override
    {
        auto input = materializeRegisterReference(
            op.getInput(),
            adaptor.getInput(),
            mappings,
            rewriter);
        auto replacements =
            getResultReplacements(op, adaptor.getOperands(), mappings);
        if (failed(input) || failed(replacements))
            return rewriter.notifyMatchFailure(
                op,
                "cannot resolve register access");
        qillr::U3Op::create(
            rewriter,
            op.getLoc(),
            *input,
            adaptor.getTheta().front(),
            adaptor.getPhi().front(),
            adaptor.getLambda().front());
        rewriter.replaceOpWithMultiple(op, *replacements);
        return success();
    }
};

struct BarrierOpLowering : QuantumToQILLRPattern<BarrierOp> {
    using QuantumToQILLRPattern::QuantumToQILLRPattern;
    LogicalResult matchAndRewrite(
        BarrierOp op,
        OneToNOpAdaptor adaptor,
        ConversionPatternRewriter &rewriter) const override
    {
        auto replacements =
            getResultReplacements(op, adaptor.getOperands(), mappings);
        if (failed(replacements))
            return rewriter.notifyMatchFailure(
                op,
                "cannot resolve barrier results");
        SmallVector<Value> input;
        for (auto [value, converted] :
             llvm::zip_equal(op.getInput(), adaptor.getInput())) {
            auto access = materializeRegisterReference(
                value,
                converted,
                mappings,
                rewriter);
            if (failed(access))
                return rewriter.notifyMatchFailure(
                    op,
                    "cannot resolve barrier register access");
            input.push_back(*access);
        }
        qillr::BarrierOp::create(rewriter, op.getLoc(), input);
        rewriter.replaceOpWithMultiple(op, *replacements);
        return success();
    }
};

struct CtrlOpLowering : QuantumToQILLRPattern<CtrlOp> {
    using QuantumToQILLRPattern::QuantumToQILLRPattern;
    LogicalResult matchAndRewrite(
        CtrlOp op,
        OneToNOpAdaptor adaptor,
        ConversionPatternRewriter &rewriter) const override
    {
        auto &body = op.getBody().front();
        auto yield = llvm::cast<YieldOp>(body.getTerminator());
        for (auto [argument, value] :
             llvm::zip_equal(body.getArguments(), yield.getArgs()))
            if (!(mappings.get(argument).mapping
                  == mappings.get(value).mapping))
                return rewriter.notifyMatchFailure(
                    op,
                    "controlled targets must preserve their storage "
                    "correspondence");

        auto replacements =
            getResultReplacements(op, adaptor.getOperands(), mappings);
        if (failed(replacements))
            return rewriter.notifyMatchFailure(
                op,
                "cannot resolve controlled result registers");
        SmallVector<Value> controls, targets;
        unsigned count = op.getNctrls().getZExtValue();
        for (auto [i, operand, converted] :
             llvm::enumerate(op.getInput(), adaptor.getOperands())) {
            auto access = materializeRegisterReference(
                operand,
                converted,
                mappings,
                rewriter);
            if (failed(access))
                return rewriter.notifyMatchFailure(
                    op,
                    "cannot resolve controlled register accesses");
            auto &group = i < count ? controls : targets;
            group.push_back(*access);
        }
        if (failed(rewriter.convertRegionTypes(
                &op.getBody(),
                *getTypeConverter())))
            return rewriter.notifyMatchFailure(
                op,
                "cannot convert controlled body arguments");
        auto ctrl =
            qillr::CtrlOp::create(rewriter, op.getLoc(), controls, targets);
        Block &convertedBody = ctrl.getBody().front();
        rewriter.eraseOp(convertedBody.getTerminator());
        rewriter.inlineBlockBefore(
            &op.getBody().front(),
            &convertedBody,
            convertedBody.end(),
            convertedBody.getArguments());
        rewriter.replaceOpWithMultiple(op, *replacements);
        return success();
    }
};

struct CtrlYieldOpLowering : OpConversionPattern<YieldOp> {
    using OpConversionPattern::OpConversionPattern;
    LogicalResult matchAndRewrite(
        YieldOp op,
        OneToNOpAdaptor,
        ConversionPatternRewriter &rewriter) const override
    {
        rewriter.replaceOpWithNewOp<qillr::YieldOp>(op);
        return success();
    }
};

struct GateOpLowering : QuantumToQILLRPattern<GateOp> {
    using QuantumToQILLRPattern::QuantumToQILLRPattern;
    LogicalResult matchAndRewrite(
        GateOp op,
        OneToNOpAdaptor,
        ConversionPatternRewriter &rewriter) const override
    {
        if (llvm::any_of(op.getFunctionType().getResults(), [](Type type) {
                return !llvm::isa<QubitType>(type);
            }))
            return rewriter.notifyMatchFailure(
                op,
                "only quantum gate results can lower to the void QILLR calling "
                "convention");

        SmallVector<Type> inputs;
        if (op.getBody().empty()) {
            if (failed(
                    getTypeConverter()->convertTypes(
                        op.getFunctionType().getInputs(),
                        inputs)))
                return rewriter.notifyMatchFailure(
                    op,
                    "cannot convert gate signature");
        } else {
            // Validate return provenance before signature conversion replaces
            // the original formal arguments. Nested callables have their own
            // ABI.
            auto formals = op.getBody().getArguments();
            for (Block &block : op.getBody()) {
                auto ret = llvm::dyn_cast<ReturnOp>(block.getTerminator());
                if (!ret) continue;
                for (Value operand : ret.getOperands())
                    for (Value origin : mappings.get(operand).origins)
                        if (!llvm::is_contained(formals, origin))
                            return rewriter.notifyMatchFailure(
                                op,
                                "gate returns must refer to formal quantum "
                                "arguments");
            }
            auto entry =
                rewriter.convertRegionTypes(&op.getBody(), *getTypeConverter());
            if (failed(entry))
                return rewriter.notifyMatchFailure(
                    op,
                    "cannot convert gate body arguments");
            llvm::append_range(inputs, (*entry)->getArgumentTypes());
        }
        NamedAttrList attrs(op->getAttrs());
        attrs.erase(op.getFunctionTypeAttrName());
        attrs.erase(op.getSymNameAttrName());
        attrs.erase(op.getResAttrsAttrName());
        auto gate = qillr::GateOp::create(
            rewriter,
            op.getLoc(),
            op.getSymName(),
            rewriter.getFunctionType(inputs, {}),
            attrs.getAttrs());
        rewriter.inlineRegionBefore(op.getBody(), gate.getBody(), gate.end());
        rewriter.eraseOp(op);
        return success();
    }
};

struct GateReturnOpLowering : OpConversionPattern<ReturnOp> {
    using OpConversionPattern::OpConversionPattern;
    LogicalResult matchAndRewrite(
        ReturnOp op,
        OneToNOpAdaptor,
        ConversionPatternRewriter &rewriter) const override
    {
        rewriter.replaceOpWithNewOp<qillr::ReturnOp>(op);
        return success();
    }
};

struct GateCallOpLowering : QuantumToQILLRPattern<GateCallOp> {
    using QuantumToQILLRPattern::QuantumToQILLRPattern;
    LogicalResult matchAndRewrite(
        GateCallOp op,
        OneToNOpAdaptor adaptor,
        ConversionPatternRewriter &rewriter) const override
    {
        auto replacements =
            getResultReplacements(op, adaptor.getOperands(), mappings);
        if (failed(replacements))
            return rewriter.notifyMatchFailure(
                op,
                "cannot resolve call result registers");
        SmallVector<Value> operands;
        for (auto [operand, converted] :
             llvm::zip_equal(op.getOperands(), adaptor.getOperands())) {
            if (!llvm::isa<QubitType>(operand.getType())) {
                if (converted.size() != 1)
                    return rewriter.notifyMatchFailure(
                        op,
                        "requires one converted classical argument");
                operands.push_back(converted.front());
                continue;
            }
            auto reference = materializeRegisterReference(
                operand,
                converted,
                mappings,
                rewriter);
            if (failed(reference))
                return rewriter.notifyMatchFailure(
                    op,
                    "cannot materialize gate argument reference");
            operands.push_back(*reference);
        }
        auto call = qillr::GateCallOp::create(
            rewriter,
            op.getLoc(),
            op.getCalleeAttr(),
            TypeRange{},
            operands);
        NamedAttrList attrs(op->getAttrs());
        attrs.erase(op.getCalleeAttrName());
        attrs.erase(op.getResAttrsAttrName());
        for (auto attr : attrs) call->setAttr(attr.getName(), attr.getValue());
        rewriter.replaceOpWithMultiple(op, *replacements);
        return success();
    }
};

static FailureOr<SmallVector<Value>> materializeOperands(
    Operation* op,
    ArrayRef<ValueRange> converted,
    const RegisterMappingInfo &mappings,
    ConversionPatternRewriter &rewriter)
{
    SmallVector<Value> operands;
    for (auto [operand, values] :
         llvm::zip_equal(op->getOperands(), converted)) {
        if (llvm::isa<QubitType>(operand.getType())) {
            auto reference = materializeRegisterReference(
                operand,
                values,
                mappings,
                rewriter);
            if (failed(reference)) return failure();
            operands.push_back(*reference);
        } else {
            if (values.size() != 1) return failure();
            operands.push_back(values.front());
        }
    }
    return operands;
}

struct FunctionCallOpLowering : QuantumToQILLRPattern<func::CallOp> {
    using QuantumToQILLRPattern::QuantumToQILLRPattern;
    LogicalResult matchAndRewrite(
        func::CallOp op,
        OneToNOpAdaptor adaptor,
        ConversionPatternRewriter &rewriter) const override
    {
        auto operands =
            materializeOperands(op, adaptor.getOperands(), mappings, rewriter);
        SmallVector<Type> results;
        if (failed(operands)
            || failed(
                getTypeConverter()->convertTypes(op.getResultTypes(), results)))
            return rewriter.notifyMatchFailure(
                op,
                "cannot convert function call signature");
        auto call = func::CallOp::create(
            rewriter,
            op.getLoc(),
            op.getCalleeAttr(),
            results,
            *operands);
        call->setAttrs(op->getAttrs());
        // The ABI returns logical references, while structural conversion
        // carries backing roots. Retain the caller's roots for qubit results;
        // their validated summaries already describe selections/permutations.
        auto replacements = getResultReplacements(
            op,
            adaptor.getOperands(),
            mappings,
            call.getResults());
        if (failed(replacements))
            return rewriter.notifyMatchFailure(
                op,
                "cannot resolve function call result roots");
        rewriter.replaceOpWithMultiple(op, *replacements);
        return success();
    }
};

template<typename OpT>
struct FunctionReturnOpLowering : QuantumToQILLRPattern<OpT> {
    using QuantumToQILLRPattern<OpT>::QuantumToQILLRPattern;
    LogicalResult matchAndRewrite(
        OpT op,
        typename OpConversionPattern<OpT>::OneToNOpAdaptor adaptor,
        ConversionPatternRewriter &rewriter) const override
    {
        auto operands = materializeOperands(
            op,
            adaptor.getOperands(),
            this->mappings,
            rewriter);
        if (failed(operands))
            return rewriter.notifyMatchFailure(
                op,
                "cannot convert return operands");
        rewriter.replaceOpWithNewOp<OpT>(op, *operands);
        return success();
    }
};

struct ExecuteOpLowering : QuantumToQILLRPattern<qpu::ExecuteOp> {
    using QuantumToQILLRPattern::QuantumToQILLRPattern;
    LogicalResult matchAndRewrite(
        qpu::ExecuteOp op,
        OneToNOpAdaptor adaptor,
        ConversionPatternRewriter &rewriter) const override
    {
        auto operands =
            materializeOperands(op, adaptor.getOperands(), mappings, rewriter);
        if (failed(operands))
            return rewriter.notifyMatchFailure(
                op,
                "cannot convert execution bindings");
        ValueRange values(*operands);
        auto execute = qpu::ExecuteOp::create(
            rewriter,
            op.getLoc(),
            op.getResultTypes(),
            op.getCircuitAttr(),
            values.take_front(op.getInput().size()),
            values.drop_front(op.getInput().size()));
        execute->setAttrs(op->getAttrs());
        rewriter.replaceOp(op, execute.getResults());
        return success();
    }
};

struct ToBitsOpLowering : OpConversionPattern<qpu::ToBitsOp> {
    using OpConversionPattern::OpConversionPattern;
    LogicalResult matchAndRewrite(
        qpu::ToBitsOp op,
        OpAdaptor adaptor,
        ConversionPatternRewriter &rewriter) const override
    {
        rewriter.replaceOpWithNewOp<qpu::ToBitsOp>(
            op,
            op.getType(),
            adaptor.getSrc());
        return success();
    }
};

struct MeasureOpLowering : QuantumToQILLRPattern<MeasureOp> {
    using QuantumToQILLRPattern::QuantumToQILLRPattern;
    LogicalResult matchAndRewrite(
        MeasureOp op,
        OneToNOpAdaptor adaptor,
        ConversionPatternRewriter &rewriter) const override
    {
        auto input = materializeRegisterReference(
            op.getInput(),
            adaptor.getInput(),
            mappings,
            rewriter);
        if (failed(input))
            return rewriter.notifyMatchFailure(
                op,
                "cannot materialize measurement reference");
        // Each measurement has independent storage. Keep tensor updates as
        // value operations so untouched slots and earlier snapshots remain
        // unchanged.
        Value result = qillr::AllocResultOp::create(
            rewriter,
            op.getLoc(),
            qillr::RRegType::get(
                getContext(),
                op.getInput().getType().getSize()));
        qillr::MeasureOp::create(rewriter, op.getLoc(), *input, result);
        SmallVector<ValueRange> replacements{
            ValueRange{result},
            adaptor.getInput()};
        rewriter.replaceOpWithMultiple(op, replacements);
        return success();
    }
};

static void populateQuantumToQILLRPatterns(
    const TypeConverter &converter,
    const RegisterMappingInfo &mappings,
    RewritePatternSet &patterns)
{
    auto* context = patterns.getContext();
    patterns.add<
        AllocOpLowering,
        GateReturnOpLowering,
        CtrlYieldOpLowering,
        ToBitsOpLowering>(converter, context);
    patterns.add<
        ForwardingOpLowering<SplitOp>,
        ForwardingOpLowering<MergeOp>,
        CtrlOpLowering,
        GateOpLowering,
        GateCallOpLowering,
        FunctionCallOpLowering,
        ExecuteOpLowering,
        FunctionReturnOpLowering<func::ReturnOp>,
        FunctionReturnOpLowering<qpu::ReturnOp>,
        DeallocOpLowering,
        MeasureOpLowering,
        UnaryOpLowering<HOp, qillr::HOp>,
        UnaryOpLowering<XOp, qillr::XOp>,
        UnaryOpLowering<YOp, qillr::YOp>,
        UnaryOpLowering<ZOp, qillr::ZOp>,
        UnaryOpLowering<IdOp, qillr::IdOp>,
        UnaryOpLowering<SXOp, qillr::SXOp>,
        UnaryOpLowering<SdgOp, qillr::SdgOp>,
        UnaryOpLowering<TOp, qillr::TOp>,
        UnaryOpLowering<TdgOp, qillr::TdgOp>,
        UnaryOpLowering<SOp, qillr::SOp>,
        UnaryOpLowering<ResetOp, qillr::ResetOp>,
        RotationOpLowering<RxOp, qillr::RxOp>,
        RotationOpLowering<RyOp, qillr::RyOp>,
        RotationOpLowering<RzOp, qillr::RzOp>,
        RotationOpLowering<PhaseOp, qillr::PhaseOp>,
        RotationOpLowering<U1Op, qillr::U1Op>,
        ControlledOpLowering<CNOTOp, qillr::CNOTOp>,
        ControlledOpLowering<CZOp, qillr::CZOp>,
        ControlledRotationOpLowering<CRyOp, qillr::CRyOp>,
        ControlledRotationOpLowering<CRzOp, qillr::CRzOp>,
        ControlledRotationOpLowering<CU1Op, qillr::CU1Op>,
        SwapOpLowering,
        CSwapOpLowering,
        ToffoliOpLowering,
        U2OpLowering,
        U3OpLowering,
        BarrierOpLowering>(converter, mappings, context);
}

struct ConvertQuantumToQILLRPass
        : mlir::impl::ConvertQuantumToQILLRBase<ConvertQuantumToQILLRPass> {
    using ConvertQuantumToQILLRBase::ConvertQuantumToQILLRBase;

    void runOnOperation() override
    {
        // Inline zero-iteration loops before requiring mappings for every
        // quantum value. Dead body arguments have no executable predecessors.
        RewritePatternSet loopPatterns(&getContext());
        populateRegionBranchOpInterfaceInliningPattern(
            loopPatterns,
            scf::WhileOp::getOperationName());
        walkAndApplyPatterns(getOperation(), std::move(loopPatterns));

        DataFlowSolver solver;
        solver.load<mlir::dataflow::DeadCodeAnalysis>();
        solver.load<mlir::dataflow::SparseConstantPropagation>();
        solver.load<dataflow::RegisterMappingAnalysis>();
        if (failed(solver.initializeAndRun(getOperation())))
            return signalPassFailure();

        RegisterMappingInfo mappings;
        if (failed(mappings.initialize(getOperation(), solver)))
            return signalPassFailure();

        QILLRTypeConverter converter(mappings);
        RewritePatternSet patterns(&getContext());
        populateQuantumToQILLRPatterns(converter, mappings, patterns);
        populateFunctionOpInterfaceTypeConversionPattern<func::FuncOp>(
            patterns,
            converter);
        populateFunctionOpInterfaceTypeConversionPattern<qpu::CircuitOp>(
            patterns,
            converter);
        populateBranchOpInterfaceTypeConversionPattern(patterns, converter);

        ConversionTarget target(getContext());
        scf::populateSCFStructuralTypeConversionsAndLegality(
            converter,
            patterns,
            target);
        target.addLegalDialect<qillr::QILLRDialect, qpu::QPUDialect>();
        target.addIllegalDialect<QuantumDialect>();
        target.addDynamicallyLegalOp<qpu::ToBitsOp>([&](qpu::ToBitsOp op) {
            return converter.isLegal(op.getOperation());
        });
        target.addDynamicallyLegalOp<qpu::ExecuteOp>([&](qpu::ExecuteOp op) {
            return converter.isLegal(op.getOperation());
        });
        target.addDynamicallyLegalOp<qpu::CircuitOp>([&](qpu::CircuitOp op) {
            return converter.isSignatureLegal(op.getFunctionType())
                   && converter.isLegal(&op.getBody());
        });
        target.addDynamicallyLegalOp<qpu::ReturnOp>([&](qpu::ReturnOp op) {
            return converter.isLegal(op.getOperation());
        });
        target.markUnknownOpDynamicallyLegal(
            [&](Operation* op) { return converter.isLegal(op); });
        target.addDynamicallyLegalOp<func::FuncOp>([&](func::FuncOp op) {
            return converter.isSignatureLegal(op.getFunctionType())
                   && converter.isLegal(&op.getBody());
        });
        if (failed(applyPartialConversion(
                getOperation(),
                target,
                std::move(patterns))))
            signalPassFailure();
    }
};

} // namespace
} // namespace mlir::quantum

std::unique_ptr<mlir::Pass> mlir::createConvertQuantumToQILLRPass()
{ return std::make_unique<quantum::ConvertQuantumToQILLRPass>(); }

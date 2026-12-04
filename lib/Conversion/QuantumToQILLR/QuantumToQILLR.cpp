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

    bool isWholeRegister(Value value) const
    {
        const auto &entry = get(value);
        if (entry.origins.size() != 1) return false;
        auto type = llvm::cast<qillr::QRegType>(entry.types.front());
        auto segment =
            RegisterSegment::get(entry.origins.front(), 0, type.getSize() - 1);
        return entry.mapping == *RegisterMapping::get({*segment});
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
        // SSA values carry one reference per distinct backing register.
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

struct RegisterAccess {
    SmallVector<Value> registers;
    SmallVector<Attribute> accesses;

    ArrayAttr getAccessAttr(Builder &builder) const
    {
        if (llvm::all_of(accesses, [](Attribute attr) {
                return llvm::isa<UnitAttr>(attr);
            }))
            return {};
        return builder.getArrayAttr(accesses);
    }
};

static FailureOr<RegisterAccess> convertRegisterAccess(
    Value value,
    ValueRange converted,
    const RegisterMappingInfo &mappings,
    Builder &builder)
{
    const auto &entry = mappings.get(value);
    if (entry.origins.size() != converted.size()) return failure();
    IRMapping registers;
    registers.map(entry.origins, converted);
    RegisterAccess result;
    for (const auto &segment : coalesceSegments(entry.mapping)) {
        Value reg = registers.lookup(segment.getOrigin());
        auto type = llvm::cast<qillr::QRegType>(reg.getType());
        result.registers.push_back(reg);
        if (segment.getSize() == 1)
            result.accesses.push_back(builder.getIndexAttr(segment.getStart()));
        else if (
            segment.getStart() == 0 && segment.getStride() == 1
            && segment.getSize() == uint64_t(type.getSize()))
            result.accesses.push_back(builder.getUnitAttr());
        else
            result.accesses.push_back(
                qillr::RangeAttr::get(
                    builder.getContext(),
                    segment.getStart(),
                    segment.getStop(),
                    segment.getStride()));
    }
    return result;
}

static FailureOr<SmallVector<SmallVector<Value>>> getResultReplacements(
    Operation* op,
    ArrayRef<ValueRange> converted,
    const RegisterMappingInfo &mappings)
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
    for (Value result : op->getResults()) {
        if (!llvm::isa<QubitType>(result.getType())) return failure();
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
        auto input = convertRegisterAccess(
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
        TargetOp::create(
            rewriter,
            op.getLoc(),
            input->registers,
            std::nullopt,
            input->getAccessAttr(rewriter));
        rewriter.replaceOpWithMultiple(op, *replacements);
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
        auto input = convertRegisterAccess(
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
        TargetOp::create(
            rewriter,
            op.getLoc(),
            input->registers,
            angle,
            std::nullopt,
            input->getAccessAttr(rewriter));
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
        auto control = convertRegisterAccess(
            op->getOperand(0),
            adaptor.getOperands()[0],
            this->mappings,
            rewriter);
        auto target = convertRegisterAccess(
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
            control->registers,
            target->registers,
            std::nullopt,
            std::nullopt,
            control->getAccessAttr(rewriter),
            target->getAccessAttr(rewriter));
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
        auto control = convertRegisterAccess(
            op.getControl(),
            adaptor.getControl(),
            this->mappings,
            rewriter);
        auto target = convertRegisterAccess(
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
            control->registers,
            target->registers,
            adaptor.getAngle().front(),
            std::nullopt,
            std::nullopt,
            control->getAccessAttr(rewriter),
            target->getAccessAttr(rewriter));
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
        auto lhs = convertRegisterAccess(
            op.getLhs(),
            adaptor.getLhs(),
            mappings,
            rewriter);
        auto rhs = convertRegisterAccess(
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
        qillr::SwapOp::create(
            rewriter,
            op.getLoc(),
            lhs->registers,
            rhs->registers,
            std::nullopt,
            std::nullopt,
            lhs->getAccessAttr(rewriter),
            rhs->getAccessAttr(rewriter));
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
        auto control = convertRegisterAccess(
            op.getControl(),
            adaptor.getControl(),
            mappings,
            rewriter);
        auto lhs = convertRegisterAccess(
            op.getLhs(),
            adaptor.getLhs(),
            mappings,
            rewriter);
        auto rhs = convertRegisterAccess(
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
        qillr::CSwapOp::create(
            rewriter,
            op.getLoc(),
            control->registers,
            lhs->registers,
            rhs->registers,
            std::nullopt,
            std::nullopt,
            std::nullopt,
            control->getAccessAttr(rewriter),
            lhs->getAccessAttr(rewriter),
            rhs->getAccessAttr(rewriter));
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
        auto control1 = convertRegisterAccess(
            op.getControl1(),
            adaptor.getControl1(),
            mappings,
            rewriter);
        auto control2 = convertRegisterAccess(
            op.getControl2(),
            adaptor.getControl2(),
            mappings,
            rewriter);
        auto target = convertRegisterAccess(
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
            control1->registers,
            control2->registers,
            target->registers,
            std::nullopt,
            std::nullopt,
            std::nullopt,
            control1->getAccessAttr(rewriter),
            control2->getAccessAttr(rewriter),
            target->getAccessAttr(rewriter));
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
        auto input = convertRegisterAccess(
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
            input->registers,
            adaptor.getPhi().front(),
            adaptor.getLambda().front(),
            std::nullopt,
            input->getAccessAttr(rewriter));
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
        auto input = convertRegisterAccess(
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
            input->registers,
            adaptor.getTheta().front(),
            adaptor.getPhi().front(),
            adaptor.getLambda().front(),
            std::nullopt,
            input->getAccessAttr(rewriter));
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
        RegisterAccess input;
        for (auto [value, converted] :
             llvm::zip_equal(op.getInput(), adaptor.getInput())) {
            auto access =
                convertRegisterAccess(value, converted, mappings, rewriter);
            if (failed(access))
                return rewriter.notifyMatchFailure(
                    op,
                    "cannot resolve barrier register access");
            input.registers.append(access->registers);
            input.accesses.append(access->accesses);
        }
        qillr::BarrierOp::create(
            rewriter,
            op.getLoc(),
            input.registers,
            ArrayAttr{},
            input.getAccessAttr(rewriter));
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
        RegisterAccess controls, targets;
        SmallVector<int32_t> segments;
        unsigned count = op.getNctrls().getZExtValue();
        for (auto [i, operand, converted] :
             llvm::enumerate(op.getInput(), adaptor.getOperands())) {
            auto access =
                convertRegisterAccess(operand, converted, mappings, rewriter);
            if (failed(access))
                return rewriter.notifyMatchFailure(
                    op,
                    "cannot resolve controlled register accesses");
            auto &group = i < count ? controls : targets;
            group.registers.append(access->registers);
            group.accesses.append(access->accesses);
            if (i >= count) segments.push_back(access->registers.size());
        }
        if (failed(rewriter.convertRegionTypes(
                &op.getBody(),
                *getTypeConverter())))
            return rewriter.notifyMatchFailure(
                op,
                "cannot convert controlled body arguments");
        auto ctrl = qillr::CtrlOp::create(
            rewriter,
            op.getLoc(),
            controls.registers,
            targets.registers,
            rewriter.getDenseI32ArrayAttr(segments),
            controls.getAccessAttr(rewriter),
            targets.getAccessAttr(rewriter));
        rewriter.inlineRegionBefore(
            op.getBody(),
            ctrl.getBody(),
            ctrl.getBody().end());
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
        SmallVector<Attribute> accesses;
        for (auto [operand, converted] :
             llvm::zip_equal(op.getOperands(), adaptor.getOperands())) {
            if (!llvm::isa<QubitType>(operand.getType())) {
                if (converted.size() != 1)
                    return rewriter.notifyMatchFailure(
                        op,
                        "requires one converted classical argument");
                operands.push_back(converted.front());
                accesses.push_back(rewriter.getUnitAttr());
                continue;
            }
            auto access =
                convertRegisterAccess(operand, converted, mappings, rewriter);
            if (failed(access) || access->registers.size() != 1)
                return rewriter.notifyMatchFailure(
                    op,
                    "requires one backing register selection per gate "
                    "argument");
            operands.push_back(access->registers.front());
            accesses.push_back(
                mappings.isWholeRegister(operand)
                    ? Attribute(rewriter.getUnitAttr())
                    : access->accesses.front());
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
        if (llvm::any_of(accesses, [](Attribute access) {
                return !llvm::isa<UnitAttr>(access);
            }))
            call.setArgumentAccessesAttr(rewriter.getArrayAttr(accesses));
        rewriter.replaceOpWithMultiple(op, *replacements);
        return success();
    }
};

struct FunctionCallOpLowering : QuantumToQILLRPattern<func::CallOp> {
    using QuantumToQILLRPattern::QuantumToQILLRPattern;
    LogicalResult matchAndRewrite(
        func::CallOp op,
        OneToNOpAdaptor adaptor,
        ConversionPatternRewriter &rewriter) const override
    {
        for (Value operand : op.getOperands())
            if (llvm::isa<QubitType>(operand.getType())
                && !mappings.isWholeRegister(operand))
                return rewriter.notifyMatchFailure(
                    op,
                    "selected or concatenated function arguments require a "
                    "selection-aware callable ABI");
        auto operands = getOneToOneAdaptorOperands(adaptor.getOperands());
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
        rewriter.replaceOp(op, call.getResults());
        return success();
    }
};

struct FunctionReturnOpLowering : QuantumToQILLRPattern<func::ReturnOp> {
    using QuantumToQILLRPattern::QuantumToQILLRPattern;
    LogicalResult matchAndRewrite(
        func::ReturnOp op,
        OneToNOpAdaptor adaptor,
        ConversionPatternRewriter &rewriter) const override
    {
        for (Value operand : op.getOperands())
            if (llvm::isa<QubitType>(operand.getType())
                && !mappings.isWholeRegister(operand))
                return rewriter.notifyMatchFailure(
                    op,
                    "selected or concatenated function results require a "
                    "selection-aware callable ABI");
        auto operands = getOneToOneAdaptorOperands(adaptor.getOperands());
        if (failed(operands))
            return rewriter.notifyMatchFailure(
                op,
                "cannot convert function return operands");
        rewriter.replaceOpWithNewOp<func::ReturnOp>(op, *operands);
        return success();
    }
};

struct MeasureOpLowering : QuantumToQILLRPattern<MeasureOp> {
    MeasureOpLowering(
        const TypeConverter &converter,
        const RegisterMappingInfo &mappings,
        IRMapping &resultRegisters,
        MLIRContext* context)
            : QuantumToQILLRPattern(converter, mappings, context),
              resultRegisters(resultRegisters)
    {}

    LogicalResult matchAndRewrite(
        MeasureOp op,
        OneToNOpAdaptor adaptor,
        ConversionPatternRewriter &rewriter) const override
    {
        Value measurement = op.getMeasurement();
        if (!measurement.hasOneUse())
            return rewriter.notifyMatchFailure(
                op,
                "requires exactly one to_bits user");
        auto toBits =
            llvm::dyn_cast<qpu::ToBitsOp>(*measurement.getUsers().begin());
        if (!toBits)
            return rewriter.notifyMatchFailure(
                op,
                "requires exactly one to_bits user");

        tensor::InsertSliceOp insert;
        for (Operation* user : toBits.getResult().getUsers()) {
            if (!llvm::isa<tensor::InsertSliceOp>(user)) continue;
            if (insert || !toBits.getResult().hasOneUse())
                return rewriter.notifyMatchFailure(
                    op,
                    "requires an exclusive to_bits/insert_slice chain");
            insert = llvm::cast<tensor::InsertSliceOp>(user);
        }
        Value destination = insert ? insert.getDest() : toBits.getResult();
        auto type = llvm::dyn_cast<ShapedType>(destination.getType());
        if (!type || !type.hasRank() || type.getRank() != 1
            || !type.hasStaticShape())
            return rewriter.notifyMatchFailure(
                op,
                "requires a static one-dimensional measurement destination");
        int64_t count = op.getInput().getType().getSize();
        int64_t extent = type.getDimSize(0);
        int64_t offset = insert ? insert.getStaticOffset(0) : 0;
        int64_t stride = insert ? insert.getStaticStride(0) : 1;
        if (offset < 0 || offset >= extent || stride <= 0
            || count - 1 > (extent - 1 - offset) / stride
            || (insert && insert.getStaticSize(0) != count))
            return rewriter.notifyMatchFailure(
                op,
                "requires a constant in-bounds measurement result selection");
        auto input = convertRegisterAccess(
            op.getInput(),
            adaptor.getInput(),
            mappings,
            rewriter);
        if (failed(input))
            return rewriter.notifyMatchFailure(
                op,
                "cannot resolve measurement input registers");

        // Validate the complete rewrite before creating operations or updating
        // the register associated with this tensor insertion chain.
        Value resultRegister = resultRegisters.lookupOrNull(destination);
        if (!resultRegister)
            resultRegister = qillr::AllocResultOp::create(
                rewriter,
                op.getLoc(),
                qillr::RRegType::get(getContext(), extent));
        RegisterAccess output;
        output.registers.push_back(resultRegister);
        if (count == 1)
            output.accesses.push_back(rewriter.getIndexAttr(offset));
        else if (offset == 0 && stride == 1 && count == extent)
            output.accesses.push_back(rewriter.getUnitAttr());
        else
            output.accesses.push_back(
                qillr::RangeAttr::get(
                    getContext(),
                    offset,
                    offset + (count - 1) * stride,
                    stride));
        qillr::MeasureOp::create(
            rewriter,
            op.getLoc(),
            input->registers,
            output.registers,
            std::nullopt,
            std::nullopt,
            input->getAccessAttr(rewriter),
            output.getAccessAttr(rewriter));
        auto read =
            qpu::ToBitsOp::create(rewriter, op.getLoc(), type, resultRegister);
        Value tensorResult = insert ? insert.getResult() : toBits.getResult();
        resultRegisters.erase(destination);
        resultRegisters.map(tensorResult, resultRegister);
        if (insert) {
            rewriter.replaceOp(insert, read);
            rewriter.eraseOp(toBits);
        } else {
            rewriter.replaceOp(toBits, read);
        }
        SmallVector<ValueRange> replacements{
            ValueRange{resultRegister},
            adaptor.getInput()};
        rewriter.replaceOpWithMultiple(op, replacements);
        return success();
    }

private:
    IRMapping &resultRegisters;
};

static void populateQuantumToQILLRPatterns(
    const TypeConverter &converter,
    const RegisterMappingInfo &mappings,
    IRMapping &resultRegisters,
    RewritePatternSet &patterns)
{
    auto* context = patterns.getContext();
    patterns.add<AllocOpLowering, GateReturnOpLowering, CtrlYieldOpLowering>(
        converter,
        context);
    patterns.add<
        ForwardingOpLowering<SplitOp>,
        ForwardingOpLowering<MergeOp>,
        CtrlOpLowering,
        GateOpLowering,
        GateCallOpLowering,
        FunctionCallOpLowering,
        FunctionReturnOpLowering,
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
        UnaryOpLowering<DeallocateOp, qillr::DeallocateOp>,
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
    patterns
        .add<MeasureOpLowering>(converter, mappings, resultRegisters, context);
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
        IRMapping resultRegisters;
        RewritePatternSet patterns(&getContext());
        populateQuantumToQILLRPatterns(
            converter,
            mappings,
            resultRegisters,
            patterns);
        populateFunctionOpInterfaceTypeConversionPattern<func::FuncOp>(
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

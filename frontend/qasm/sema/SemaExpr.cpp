#include "qasm/sema/Sema.h"

#include <algorithm>
#include <llvm/ADT/STLExtras.h>
#include <llvm/Support/CheckedArithmetic.h>
#include <llvm/Support/SaveAndRestore.h>

namespace quantum::frontend::detail {

using Kind = ast::Type::Kind;

static bool isEqualityOperator(ast::Expr::Operator op)
{
    return op == ast::Expr::Operator::Equal
           || op == ast::Expr::Operator::NotEqual;
}

static bool isComparisonOperator(ast::Expr::Operator op)
{
    using Op = ast::Expr::Operator;
    return isEqualityOperator(op) || op == Op::Less || op == Op::LessEqual
           || op == Op::Greater || op == Op::GreaterEqual;
}

static bool isBitwiseOperator(ast::Expr::Operator op)
{
    using Op = ast::Expr::Operator;
    return op == Op::BitAnd || op == Op::BitOr || op == Op::BitXor;
}

ast::Type*
SemanticTypeChecker::typeUnary(ast::Expr &expression, ast::Expr::Unary &node)
{
    using Op = ast::Expr::Operator;
    if (!node.operand) {
        diagnose(expression.source.Start, "null unary operand");
        return nullptr;
    }
    if (!typeExpression(node.operand)) return nullptr;
    expression.isConstant = node.operand->isConstant;
    auto* lhs = node.operand->type;
    if (node.op == Op::LogicalNot && boolean(*lhs)) {
        auto* result = scalar(Kind::Bool);
        if (!convert(node.operand, *result, Conversion::Promotion))
            return nullptr;
        return result;
    }
    if ((node.op == Op::Plus || node.op == Op::Minus) && numeric(*lhs)
        && lhs->kind != Kind::Bool) {
        if (!checkConstantOperation(expression, *lhs)) return nullptr;
        return lhs;
    }
    if (node.op == Op::BitNot && (integer(*lhs) || lhs->kind == Kind::Bit)) {
        if (integer(*lhs) && !lhs->width) {
            diagnose(
                expression.source.Start,
                "bitwise operations require an explicit integer width");
            return nullptr;
        }
        return lhs;
    }
    diagnose(
        expression.source.Start,
        "invalid operand type for unary operator");
    return nullptr;
}

ast::Type* SemanticTypeChecker::typeBooleanBinary(ast::Expr::Binary &node)
{
    auto* result = scalar(Kind::Bool);
    if (!convert(node.lhs, *result, Conversion::Promotion)
        || !convert(node.rhs, *result, Conversion::Promotion))
        return nullptr;
    return result;
}

ast::Type*
SemanticTypeChecker::typeShift(ast::Expr &expression, ast::Expr::Binary &node)
{
    auto* lhs = node.lhs->type;
    auto* rhs = node.rhs->type;
    if ((!integer(*lhs) && lhs->kind != Kind::Bit) || !integer(*rhs)) {
        diagnose(expression.source.Start, "invalid shift operand types");
        return nullptr;
    }
    if (node.rhs->isConstant
        && ConstantEvaluator::canEvaluateInteger(*node.rhs)) {
        auto amount = constantEvaluator.evaluateInteger(*node.rhs);
        if (!amount) return nullptr;
        if (amount->isNegative()) {
            diagnose(expression.source.Start, "negative shift count");
            return nullptr;
        }
    }
    if (!checkConstantOperation(expression, *lhs)) return nullptr;
    return lhs;
}

ast::Type* SemanticTypeChecker::typeBitBinary(
    ast::Expr &expression,
    ast::Expr::Binary &node)
{
    auto* lhs = node.lhs->type;
    auto* rhs = node.rhs->type;
    bool bitwise = isBitwiseOperator(node.op);
    bool comparison = isComparisonOperator(node.op);
    if (lhs->kind == Kind::Bit && sameType(*lhs, *rhs)
        && (bitwise || comparison))
        return comparison ? scalar(Kind::Bool) : lhs;
    if (unit->language == ast::Language::QASM3 && isEqualityOperator(node.op)) {
        auto* bits = lhs->kind == Kind::Bit ? lhs : rhs;
        auto* other = lhs->kind == Kind::Bit ? node.rhs : node.lhs;
        if (integer(*other->type) && !bits->width && !bits->element
            && (bits->shape.empty()
                || (bits->shape.size() == 1 && bits->shape[0]
                    && *bits->shape[0]))) {
            uint64_t width = bits->shape.empty() ? 1 : *bits->shape[0];
            if (other->isConstant) {
                if (!ConstantEvaluator::canEvaluateInteger(*other)) {
                    diagnose(
                        other->source.Start,
                        "constant bit-sequence comparison integer is not "
                        "supported yet");
                    return nullptr;
                }
                auto value = constantEvaluator.evaluateInteger(*other);
                if (!value) return nullptr;
                if (value->isNegative() || value->getActiveBits() > width) {
                    diagnose(
                        other->source.Start,
                        "comparison value does not fit in the bit sequence");
                    return nullptr;
                }
            } else if (other->type->getScalarWidth() != width) {
                diagnose(
                    other->source.Start,
                    "comparison integer width must match the bit sequence "
                    "length");
                return nullptr;
            }
            // This mixed equality compares little-endian bit patterns. Keep
            // the integer exact rather than truncating it to the bit width.
            return scalar(Kind::Bool);
        }
    }
    diagnose(expression.source.Start, "incompatible bit-register operands");
    return nullptr;
}

ast::Type* SemanticTypeChecker::typeNumericBinary(
    ast::Expr &expression,
    ast::Expr::Binary &node)
{
    using Op = ast::Expr::Operator;
    auto* lhs = node.lhs->type;
    auto* rhs = node.rhs->type;
    bool equality = isEqualityOperator(node.op);
    bool comparison = isComparisonOperator(node.op);
    bool bitwise = isBitwiseOperator(node.op);
    auto* common = commonNumeric(*lhs, *rhs);
    if (!common || (!equality && comparison && common->kind == Kind::Complex)
        || ((bitwise || node.op == Op::Remainder) && !integer(*common))) {
        diagnose(
            expression.source.Start,
            "invalid operand types for binary operator");
        return nullptr;
    }
    if (!convert(node.lhs, *common, Conversion::Promotion)
        || !convert(node.rhs, *common, Conversion::Promotion))
        return nullptr;
    if ((node.op == Op::Divide || node.op == Op::Remainder) && integer(*rhs)
        && node.rhs->isConstant
        && ConstantEvaluator::canEvaluateInteger(*node.rhs)) {
        auto divisor = constantEvaluator.evaluateInteger(*node.rhs);
        if (!divisor) return nullptr;
        if (divisor->isZero()) {
            diagnose(expression.source.Start, "division by zero");
            return nullptr;
        }
    }
    if (!comparison && !checkConstantOperation(expression, *common))
        return nullptr;
    return comparison ? scalar(Kind::Bool) : common;
}

ast::Type*
SemanticTypeChecker::typeBinary(ast::Expr &expression, ast::Expr::Binary &node)
{
    using Op = ast::Expr::Operator;
    if (!node.lhs || !node.rhs) {
        diagnose(expression.source.Start, "null binary operand");
        return nullptr;
    }
    switch (node.op) {
    case Op::Add:
    case Op::Subtract:
    case Op::Multiply:
    case Op::Divide:
    case Op::Remainder:
    case Op::Power:
    case Op::ShiftLeft:
    case Op::ShiftRight:
    case Op::BitAnd:
    case Op::BitOr:
    case Op::BitXor:
    case Op::LogicalAnd:
    case Op::LogicalOr:
    case Op::Equal:
    case Op::NotEqual:
    case Op::Less:
    case Op::LessEqual:
    case Op::Greater:
    case Op::GreaterEqual: break;
    default:
        diagnose(expression.source.Start, "invalid binary operator");
        return nullptr;
    }
    if (!typeExpression(node.lhs) || !typeExpression(node.rhs)) return nullptr;
    expression.isConstant = node.lhs->isConstant && node.rhs->isConstant;
    auto* lhs = node.lhs->type;
    auto* rhs = node.rhs->type;
    if (node.op == Op::LogicalAnd || node.op == Op::LogicalOr) {
        if (!boolean(*lhs) || !boolean(*rhs)) {
            diagnose(
                expression.source.Start,
                "logical operators require scalar Boolean operands");
            return nullptr;
        }
        return typeBooleanBinary(node);
    }
    if (node.op == Op::ShiftLeft || node.op == Op::ShiftRight)
        return typeShift(expression, node);
    if (isEqualityOperator(node.op) && boolean(*lhs) && boolean(*rhs))
        return typeBooleanBinary(node);
    if (lhs->kind == Kind::Bit || rhs->kind == Kind::Bit)
        return typeBitBinary(expression, node);
    return typeNumericBinary(expression, node);
}

bool SemanticTypeChecker::checkBuiltinArity(
    ast::Expr &expression,
    const ast::Expr::Call &call,
    size_t count)
{
    if (call.arguments.size() == count) return true;
    diagnose(
        expression.source.Start,
        "wrong number of built-in function arguments");
    return false;
}

ast::Type*
SemanticTypeChecker::typeSizeof(ast::Expr &expression, ast::Expr::Call &call)
{
    if (call.arguments.empty() || call.arguments.size() > 2) {
        diagnose(
            expression.source.Start,
            "sizeof requires one or two arguments");
        return nullptr;
    }
    auto* type = call.arguments[0]->type;
    if (type->shape.empty()
        || (call.arguments.size() == 2 && !integer(*call.arguments[1]->type))) {
        diagnose(expression.source.Start, "invalid sizeof operands");
        return nullptr;
    }
    expression.isConstant =
        call.arguments.size() == 1 || call.arguments[1]->isConstant;
    if (expression.isConstant && !constantEvaluator.evaluateInteger(expression))
        return nullptr;
    return scalar(Kind::UInt);
}

ast::Type* SemanticTypeChecker::typeComplexComponent(
    ast::Expr &expression,
    ast::Expr::Call &call)
{
    if (!checkBuiltinArity(expression, call, 1)) return nullptr;
    if (call.arguments[0]->type->kind != Kind::Complex) {
        diagnose(
            expression.source.Start,
            "real and imag require a complex argument");
        return nullptr;
    }
    return call.arguments[0]->type->element;
}

ast::Type* SemanticTypeChecker::typeBitFunction(
    ast::Expr &expression,
    ast::Expr::Call &call,
    llvm::StringRef name)
{
    if (!checkBuiltinArity(expression, call, name == "popcount" ? 1 : 2))
        return nullptr;
    auto* type = call.arguments[0]->type;
    if ((type->kind != Kind::Bit && type->kind != Kind::UInt)
        || (type->kind == Kind::UInt && !type->width)
        || (call.arguments.size() == 2 && !integer(*call.arguments[1]->type))) {
        diagnose(
            expression.source.Start,
            "invalid bit-function argument types");
        return nullptr;
    }
    return name == "popcount" ? scalar(Kind::UInt) : type;
}

ast::Type* SemanticTypeChecker::typeBinaryMathFunction(
    ast::Expr &expression,
    ast::Expr::Call &call,
    llvm::StringRef name)
{
    if (!checkBuiltinArity(expression, call, 2)) return nullptr;
    auto* result =
        commonNumeric(*call.arguments[0]->type, *call.arguments[1]->type);
    if (!result || (name == "mod" && result->kind == Kind::Complex)) {
        diagnose(
            expression.source.Start,
            "invalid mathematical function argument types");
        return nullptr;
    }
    for (auto*&argument : call.arguments)
        if (!convert(argument, *result, Conversion::Promotion)) return nullptr;
    return result;
}

ast::Type* SemanticTypeChecker::typeUnaryMathFunction(
    ast::Expr &expression,
    ast::Expr::Call &call,
    llvm::StringRef name)
{
    if (!checkBuiltinArity(expression, call, 1)) return nullptr;
    auto* type = call.arguments[0]->type;
    if (type->kind == Kind::Complex && (name == "exp" || name == "sqrt"))
        return type;
    if (!numeric(*type) || type->kind == Kind::Complex) {
        diagnose(
            expression.source.Start,
            "mathematical function requires a real scalar argument");
        return nullptr;
    }
    auto* result = type->kind == Kind::Float ? type : scalar(Kind::Float);
    if (!convert(call.arguments[0], *result, Conversion::Promotion))
        return nullptr;
    return result;
}

ast::Type* SemanticTypeChecker::typeBuiltinCall(
    ast::Expr &expression,
    ast::Expr::Call &call,
    ast::Symbol &callee)
{
    auto name = llvm::StringRef(callee.name);
    if (!call.operands.empty()) {
        diagnose(
            expression.source.Start,
            "classical function cannot take quantum operands");
        return nullptr;
    }
    expression.isConstant =
        llvm::all_of(call.arguments, [](auto* arg) { return arg->isConstant; });
    if (name == "sizeof") return typeSizeof(expression, call);
    if (name == "real" || name == "imag")
        return typeComplexComponent(expression, call);
    if (name == "popcount" || name == "rotl" || name == "rotr")
        return typeBitFunction(expression, call, name);
    if (name == "mod" || name == "pow")
        return typeBinaryMathFunction(expression, call, name);
    return typeUnaryMathFunction(expression, call, name);
}

static const ast::Symbol* storageRoot(const ast::Expr &expression)
{
    if (std::holds_alternative<ast::Expr::Name>(expression.payload))
        return expression.symbol;
    if (auto* index = std::get_if<ast::Expr::Index>(&expression.payload))
        return index->base ? storageRoot(*index->base) : nullptr;
    return nullptr;
}

bool SemanticTypeChecker::checkSubroutineReferences(
    ast::Expr &expression,
    ast::Expr::Call &call)
{
    auto &signature = *call.callee->type;
    for (size_t i = 0; i < call.arguments.size(); ++i) {
        auto* argument = call.arguments[i];
        auto* formal = signature.parameters[i];
        if (formal->kind != Kind::Qubit && formal->kind != Kind::Array)
            continue;
        if (formal->kind == Kind::Qubit && !argument->reference) {
            diagnose(
                argument->source.Start,
                "quantum argument has no storage identity");
            return false;
        }
        for (size_t j = 0; j < i; ++j) {
            auto* previous = call.arguments[j];
            if (signature.parameters[j]->kind != formal->kind) continue;
            if (formal->kind == Kind::Qubit) {
                auto relation = previous->reference
                                    ? compareOverlap(
                                          *previous->reference,
                                          *argument->reference)
                                    : ReferenceRelation::Unknown;
                if (relation == ReferenceRelation::Disjoint) continue;
                diagnose(
                    argument->source.Start,
                    relation == ReferenceRelation::Overlapping
                        ? "subroutine quantum arguments must refer to distinct "
                          "qubits"
                        : "subroutine quantum argument overlap cannot be "
                          "determined");
                return false;
            }
            if (signature.directions[i] == ast::Direction::Input
                && signature.directions[j] == ast::Direction::Input)
                continue;
            auto* root = storageRoot(*argument);
            auto* previousRoot = storageRoot(*previous);
            // Array parameters may alias, unlike checked quantum parameters.
            if (root && previousRoot && root != previousRoot
                && !root->parameterOf && !previousRoot->parameterOf)
                continue;
            diagnose(
                expression.source.Start,
                "mutable array argument overlap cannot be excluded");
            return false;
        }
    }
    return true;
}

ast::Type*
SemanticTypeChecker::typeCall(ast::Expr &expression, ast::Expr::Call &call)
{
    if (!call.callee) {
        diagnose(expression.source.Start, "call expression requires a callee");
        return nullptr;
    }
    if (!typeExpression(call.callee)) return nullptr;
    for (auto*&arg : call.arguments) {
        if (!arg) {
            diagnose(
                expression.source.Start,
                "missing call argument expression");
            return nullptr;
        }
        if (!typeExpression(arg)) return nullptr;
    }
    for (auto*&operand : call.operands) {
        if (!operand) {
            diagnose(expression.source.Start, "missing quantum-call operand");
            return nullptr;
        }
        if (!typeExpression(operand)) return nullptr;
    }
    auto* callee = call.callee->symbol;
    if (callee && !callee->declaration
        && callee->kind == ast::SymbolKind::Extern) {
        if (!call.operands.empty()) {
            diagnose(
                expression.source.Start,
                "built-in functions do not accept quantum operands");
            return nullptr;
        }
        auto* result = typeBuiltinCall(expression, call, *callee);
        if (!result) return nullptr;
        ast::Type signature;
        signature.kind = Kind::Callable;
        signature.result = result;
        for (auto* argument : call.arguments) {
            signature.parameters.push_back(argument->type);
            signature.directions.push_back(ast::Direction::None);
        }
        call.callee->type = context.addType(std::move(signature));
        return result;
    }
    auto* signature = call.callee->type;
    if (signature->kind != Kind::Callable || !signature->result) {
        diagnose(
            expression.source.Start,
            "expression does not refer to a callable function");
        return nullptr;
    }
    if (callee
        && (callee->kind == ast::SymbolKind::Gate
            || callee->kind == ast::SymbolKind::Opaque)) {
        diagnose(
            expression.source.Start,
            "gate applications do not produce expression values");
        return nullptr;
    }
    if (callee && callee->kind == ast::SymbolKind::Subroutine
        && (unit->language != ast::Language::QASM3 || !call.operands.empty())) {
        diagnose(
            expression.source.Start,
            "subroutine calls require OpenQASM 3 parenthesized arguments");
        return nullptr;
    }
    if (signature->directions.size() != signature->parameters.size()
        || llvm::is_contained(signature->parameters, nullptr)) {
        diagnose(expression.source.Start, "invalid callable signature");
        return nullptr;
    }
    std::vector<ast::Expr**> arguments;
    size_t classical = 0, quantum = 0;
    for (auto* formal : signature->parameters) {
        if (call.operands.empty()) {
            if (classical == call.arguments.size()) break;
            arguments.push_back(&call.arguments[classical++]);
        } else if (formal->kind == Kind::Qubit) {
            if (quantum == call.operands.size()) break;
            arguments.push_back(&call.operands[quantum++]);
        } else {
            if (classical == call.arguments.size()) break;
            arguments.push_back(&call.arguments[classical++]);
        }
    }
    if (arguments.size() != signature->parameters.size()
        || classical != call.arguments.size()
        || quantum != call.operands.size()) {
        diagnose(
            expression.source.Start,
            "function argument count does not match its signature");
        return nullptr;
    }
    for (auto [argument, formal, direction] : llvm::zip_equal(
             arguments,
             signature->parameters,
             signature->directions)) {
        auto*&arg = *argument;
        bool reference = formal->kind == Kind::Qubit
                         || formal->kind == Kind::Array
                         || direction == ast::Direction::Output
                         || direction == ast::Direction::InOut;
        if (reference) {
            bool writable = direction == ast::Direction::Output
                            || direction == ast::Direction::InOut;
            if (!sameType(*arg->type, *formal)
                || arg->category == ast::Expr::ValueCategory::Value
                || (writable
                    && arg->category != ast::Expr::ValueCategory::MutableStorage
                    && formal->kind != Kind::Qubit)) {
                diagnose(arg->source.Start, "incompatible reference argument");
                return nullptr;
            }
        } else if (!convert(arg, *formal, Conversion::Promotion))
            return nullptr;
    }
    if (callee && callee->kind == ast::SymbolKind::Subroutine
        && !checkSubroutineReferences(expression, call))
        return nullptr;
    expression.isConstant = false;
    return signature->result;
}

std::optional<int64_t> SemanticTypeChecker::constantIndex(ast::Expr &expression)
{
    if (!expression.isConstant) return std::nullopt;
    if (!ConstantEvaluator::canEvaluateInteger(expression)) {
        diagnose(
            expression.source.Start,
            "constant index expression is not supported yet");
        return std::nullopt;
    }
    auto value = constantEvaluator.evaluateInteger(expression);
    if (!value) return std::nullopt;
    if (!value->isSignedIntN(64)) {
        diagnose(expression.source.Start, "index exceeds the supported range");
        return std::nullopt;
    }
    return value->getSExtValue();
}

std::optional<uint64_t> SemanticTypeChecker::selectionSize(
    ast::Expr &selector,
    uint64_t extent,
    std::vector<IndexSelection>* selections)
{
    auto checkIndex = [&](int64_t index) {
        auto normalized = normalizeIndex(index, extent);
        if (!normalized)
            diagnose(
                selector.source.Start,
                "index is outside the source extent");
        return normalized;
    };
    if (auto* range = std::get_if<ast::Expr::Range>(&selector.payload)) {
        if (!selector.isConstant) return {};
        int64_t step = 1;
        if (range->step) {
            auto value = constantIndex(*range->step);
            if (!value) return {};
            step = *value;
        }
        if (!step) {
            diagnose(selector.source.Start, "range step cannot be zero");
            return {};
        }
        int64_t first = step > 0 ? 0 : static_cast<int64_t>(extent - 1);
        int64_t last = step > 0 ? static_cast<int64_t>(extent - 1) : 0;
        if (range->start) {
            auto value = constantIndex(*range->start);
            if (!value) return {};
            first = *value;
        }
        if (range->stop) {
            auto value = constantIndex(*range->stop);
            if (!value) return {};
            last = *value;
        }
        auto start = checkIndex(first), stop = checkIndex(last);
        if (!start || !stop) return {};
        if ((step > 0 && *start > *stop) || (step < 0 && *start < *stop)) {
            diagnose(
                selector.source.Start,
                "register selection cannot be empty");
            return {};
        }
        uint64_t count = ast::inclusiveRangeSize(*start, step, *stop);
        if (selections)
            selections->push_back(
                {static_cast<int64_t>(*start), count == 1 ? 1 : step, count});
        return count;
    }
    if (auto* set = std::get_if<ast::Expr::Aggregate>(&selector.payload)) {
        if (set->kind != ast::Expr::Aggregate::Kind::Set
            || !selector.isConstant)
            return {};
        for (auto* element : set->elements) {
            auto index = constantIndex(*element);
            if (!index) return {};
            auto normalized = checkIndex(*index);
            if (!normalized) return {};
            if (selections)
                selections->push_back(
                    {static_cast<int64_t>(*normalized), 1, 1});
        }
        return set->elements.size();
    }
    if (selector.isConstant) {
        auto index = constantIndex(selector);
        if (!index) return {};
        auto normalized = checkIndex(*index);
        if (!normalized) return {};
        if (selections)
            selections->push_back({static_cast<int64_t>(*normalized), 1, 1});
    }
    return 1;
}

ast::Type*
SemanticTypeChecker::typeIndex(ast::Expr &expression, ast::Expr::Index &index)
{
    auto* base = typeExpression(index.base);
    if (!base) return nullptr;
    bool array = base->kind == Kind::Array;
    bool integerBits = integer(*base);
    if ((!array && base->kind != Kind::Qubit && base->kind != Kind::Bit
         && !integerBits)
        || (base->shape.empty() && !integerBits)
        || (integerBits && !base->width)) {
        diagnose(
            expression.source.Start,
            "expression is not indexable with a known extent");
        return nullptr;
    }
    std::vector<std::optional<uint64_t>> dimensions =
        integerBits ? std::vector<std::optional<uint64_t>>{base->width}
                    : base->shape;
    if (index.selectors.empty() || index.selectors.size() > dimensions.size()) {
        diagnose(expression.source.Start, "wrong number of index selectors");
        return nullptr;
    }
    std::vector<std::optional<uint64_t>> resultShape;
    std::vector<IndexSelection> selections;
    expression.isConstant = index.base->isConstant;
    for (size_t i = 0; i < index.selectors.size(); ++i) {
        auto*&selector = index.selectors[i];
        {
            llvm::SaveAndRestore guard(sizeExpression, true);
            if (!typeExpression(selector)) return nullptr;
        }
        bool range =
            std::holds_alternative<ast::Expr::Range>(selector->payload);
        auto* set = std::get_if<ast::Expr::Aggregate>(&selector->payload);
        bool gather = set && set->kind == ast::Expr::Aggregate::Kind::Set;
        if ((!range && !gather && !integer(*selector->type))
            || (array && gather)) {
            diagnose(
                selector->source.Start,
                "invalid selector for this source type");
            return nullptr;
        }
        if (base->kind == Kind::Qubit && !selector->isConstant) {
            diagnose(
                selector->source.Start,
                "runtime quantum indexing is not supported");
            return nullptr;
        }
        auto errorBefore = errorCount;
        auto size = dimensions[i]
                        ? selectionSize(
                              *selector,
                              *dimensions[i],
                              base->kind == Kind::Qubit ? &selections : nullptr)
                        : std::nullopt;
        if (errorCount != errorBefore) return nullptr;
        if (range || gather)
            resultShape.push_back(size);
        else if (integerBits)
            resultShape.push_back(1);
        expression.isConstant &= selector->isConstant;
    }
    resultShape.insert(
        resultShape.end(),
        dimensions.begin() + index.selectors.size(),
        dimensions.end());
    expression.category = index.base->category;
    if (base->kind == Kind::Qubit) {
        if (!index.base->reference
            || index.base->category != ast::Expr::ValueCategory::Reference) {
            diagnose(
                expression.source.Start,
                "quantum selection requires a storage reference");
            return nullptr;
        }
        ast::ReferenceView view;
        for (auto selection : selections) {
            auto selected = selectReference(
                *index.base->reference,
                selection.start,
                selection.stride,
                selection.count);
            if (!selected || !appendReference(view, *selected)) {
                diagnose(
                    expression.source.Start,
                    "quantum selection exceeds the supported range");
                return nullptr;
            }
        }
        if (!recordReference(expression, std::move(view))) return nullptr;
    }
    if (array && resultShape.empty()) return base->element;
    if (array)
        return context.addType(
            ast::Type{
                .kind = Kind::Array,
                .element = base->element,
                .shape = std::move(resultShape)});
    return context.addType(
        ast::Type{
            .kind = integerBits ? Kind::Bit : base->kind,
            .shape = std::move(resultShape)});
}

ast::Type* SemanticTypeChecker::typeArrayInitializer(
    ast::Expr &expression,
    ast::Expr::Aggregate &aggregate,
    ast::Type* expected)
{
    if (expected->shape.empty()
        || expected->shape[0] != aggregate.elements.size()) {
        diagnose(
            expression.source.Start,
            "array initializer shape does not match the declaration");
        return nullptr;
    }
    auto* childType = expected->element;
    if (expected->shape.size() > 1) {
        auto shape = expected->shape;
        shape.erase(shape.begin());
        childType = context.addType(
            ast::Type{
                .kind = Kind::Array,
                .element = expected->element,
                .shape = std::move(shape)});
    }
    for (auto*&child : aggregate.elements)
        if (!typeExpression(child, childType)
            || !convert(child, *childType, Conversion::Assignment))
            return nullptr;
    expression.isConstant = llvm::all_of(aggregate.elements, [](auto* child) {
        return child->isConstant;
    });
    return expected;
}

bool SemanticTypeChecker::recordReference(
    ast::Expr &expression,
    ast::ReferenceView view)
{
    if (!view.extent) {
        diagnose(
            expression.source.Start,
            "quantum reference selection cannot be empty");
        return false;
    }
    auto overlap = internalOverlap(view);
    if (overlap != ReferenceRelation::Disjoint) {
        diagnose(
            expression.source.Start,
            overlap == ReferenceRelation::Overlapping
                ? "quantum reference selection contains duplicate storage "
                  "locations"
                : "quantum reference overlap cannot be determined");
        return false;
    }
    expression.reference = context.addReference(std::move(view));
    return true;
}

ast::Type* SemanticTypeChecker::typeConcatenation(
    ast::Expr &expression,
    ast::Expr::Aggregate &aggregate)
{
    auto* element = aggregate.elements[0]->type;
    if (element->kind != Kind::Array && element->kind != Kind::Qubit
        && element->kind != Kind::Bit) {
        diagnose(
            expression.source.Start,
            "concatenation requires registers or arrays");
        return nullptr;
    }
    auto result = *element;
    if (result.shape.empty()) result.shape = {1};
    uint64_t extent = 0;
    bool known = true;
    bool mutableStorage = true;
    for (auto* child : aggregate.elements) {
        auto type = *child->type;
        if (type.shape.empty()) type.shape = {1};
        auto count = type.shape[0];
        type.shape[0] = result.shape[0];
        if (!sameType(type, result)) {
            diagnose(
                child->source.Start,
                "concatenation element types or shapes do not match");
            return nullptr;
        }
        mutableStorage &=
            child->category == ast::Expr::ValueCategory::MutableStorage;
        if (!count) {
            known = false;
            continue;
        }
        auto combined = llvm::checkedAddUnsigned(extent, *count);
        if (!combined || *combined > uint64_t(INT64_MAX)) {
            diagnose(
                child->source.Start,
                "concatenated extent exceeds the supported size range");
            return nullptr;
        }
        extent = *combined;
    }
    if (result.kind == Kind::Qubit) {
        ast::ReferenceView view;
        for (auto* child : aggregate.elements) {
            if (child->category != ast::Expr::ValueCategory::Reference
                || !child->reference) {
                diagnose(
                    child->source.Start,
                    "quantum concatenation requires storage references");
                return nullptr;
            }
            if (!appendReference(view, *child->reference)) {
                diagnose(
                    child->source.Start,
                    "concatenated extent exceeds the supported size range");
                return nullptr;
            }
        }
        if (!recordReference(expression, std::move(view))) return nullptr;
    }
    result.shape[0] = known ? std::optional<uint64_t>(extent) : std::nullopt;
    if (result.kind != Kind::Array)
        expression.category = mutableStorage
                                  ? ast::Expr::ValueCategory::MutableStorage
                                  : ast::Expr::ValueCategory::Reference;
    return context.addType(std::move(result));
}

ast::Type*
SemanticTypeChecker::typeInferredAggregate(ast::Expr::Aggregate &aggregate)
{
    auto* element = aggregate.elements[0]->type;
    for (auto* child : aggregate.elements) {
        if (aggregate.kind == ast::Expr::Aggregate::Kind::Set
            && !integer(*child->type)) {
            diagnose(
                child->source.Start,
                "index sets require integer elements");
            return nullptr;
        }
        if (sameType(*element, *child->type)) continue;
        auto* common = commonNumeric(*element, *child->type);
        if (!common) {
            diagnose(
                child->source.Start,
                "aggregate element types or shapes do not match");
            return nullptr;
        }
        element = common;
    }
    for (auto*&child : aggregate.elements)
        if (!convert(child, *element, Conversion::Promotion)) return nullptr;
    auto shape =
        std::vector<std::optional<uint64_t>>{aggregate.elements.size()};
    auto* base = element;
    if (element->kind == Kind::Array) {
        shape.insert(shape.end(), element->shape.begin(), element->shape.end());
        base = element->element;
    }
    return context.addType(
        ast::Type{
            .kind = Kind::Array,
            .element = base,
            .shape = std::move(shape)});
}

ast::Type* SemanticTypeChecker::typeAggregate(
    ast::Expr &expression,
    ast::Expr::Aggregate &aggregate,
    ast::Type* expected)
{
    using Aggregate = ast::Expr::Aggregate;
    if (aggregate.elements.empty()) {
        diagnose(expression.source.Start, "empty aggregate is not supported");
        return nullptr;
    }
    if (aggregate.kind == Aggregate::Kind::Array && expected
        && expected->kind == Kind::Array)
        return typeArrayInitializer(expression, aggregate, expected);
    for (auto*&child : aggregate.elements)
        if (!typeExpression(child)) return nullptr;
    expression.isConstant = llvm::all_of(aggregate.elements, [](auto* child) {
        return child->isConstant;
    });
    if (aggregate.kind == Aggregate::Kind::Concat)
        return typeConcatenation(expression, aggregate);
    return typeInferredAggregate(aggregate);
}

ast::Type* SemanticTypeChecker::visit(
    ast::Expr &expression,
    ast::Expr::Literal &node,
    ast::Type*)
{
    expression.isConstant = true;
    switch (node.kind) {
    case ast::Expr::LiteralKind::Integer:
    {
        // QASM2 parameter arithmetic is real-valued;
        // designators remain integers.
        if (unit->language == ast::Language::QASM2 && !sizeExpression)
            return scalar(Kind::Float, ast::Type::defaultFloatWidth);
        auto value = constantEvaluator.evaluateInteger(expression);
        if (!value) return nullptr;
        auto bits = std::max<uint64_t>(
            ast::Type::defaultIntegerWidth,
            value->getSignificantBits());
        if (bits > (1u << 24) - 1) {
            diagnose(
                expression.source.Start,
                "integer literal width is not supported by "
                "MLIR");
            return nullptr;
        }
        return scalar(Kind::Int, bits);
    }
    case ast::Expr::LiteralKind::Real: return scalar(Kind::Float, 64);
    case ast::Expr::LiteralKind::Boolean: return scalar(Kind::Bool);
    case ast::Expr::LiteralKind::Imaginary:
    {
        auto number = llvm::StringRef(node.spelling).drop_back(2).trim();
        auto width = number.find_first_of(".eE") != llvm::StringRef::npos
                         ? std::optional<uint64_t>(64)
                         : std::nullopt;
        return context.addType(
            ast::Type{
                .kind = Kind::Complex,
                .element = scalar(Kind::Float, width)});
    }
    case ast::Expr::LiteralKind::BitString:
    {
        uint64_t count = llvm::count_if(node.spelling, [](char c) {
            return c == '0' || c == '1';
        });
        return context.addType(ast::Type{.kind = Kind::Bit, .shape = {count}});
    }
    }
    return nullptr;
}

ast::Type* SemanticTypeChecker::visit(
    ast::Expr &expression,
    ast::Expr::Name &node,
    ast::Type*)
{
    if (llvm::StringRef(node.spelling).starts_with("$")) {
        diagnose(
            expression.source.Start,
            "hardware qubit operands are not supported");
        return nullptr;
    }
    auto* symbol = expression.symbol;
    if (!symbol) return nullptr;
    if (symbol->name != node.spelling) {
        diagnose(
            expression.source.Start,
            "identifier does not match its name binding");
        return nullptr;
    }
    if (symbol->kind == ast::SymbolKind::Gate && !symbol->declaration) {
        diagnose(expression.source.Start, "gate has no declaration");
        return nullptr;
    }
    if (!symbol->declaration && symbol->kind != ast::SymbolKind::Constant
        && symbol->kind != ast::SymbolKind::Extern) {
        diagnose(
            expression.source.Start,
            "identifier has no supported declaration");
        return nullptr;
    }
    if (!symbol->type && !symbol->declaration)
        symbol->type = symbol->kind == ast::SymbolKind::Constant
                           ? scalar(Kind::Float, 64)
                           : scalar(Kind::Callable);
    if (!symbol->type) {
        diagnose(expression.source.Start, "identifier has no resolved type");
        return nullptr;
    }
    if (symbol->type->kind == Kind::Qubit) {
        if (!symbol->reference) {
            diagnose(
                expression.source.Start,
                "quantum reference has no storage identity");
            return nullptr;
        }
        expression.reference = symbol->reference;
    }
    expression.isConstant = symbol->kind == ast::SymbolKind::Constant;
    if (auto* declaration = symbol->declaration
                                ? std::get_if<ast::Stmt::VariableDeclaration>(
                                      &symbol->declaration->payload)
                                : nullptr)
        expression.isConstant |= declaration->type.isConst;
    expression.category =
        symbol->type->kind == Kind::Qubit ? ast::Expr::ValueCategory::Reference
        : symbol->isMutable ? ast::Expr::ValueCategory::MutableStorage
        : expression.isConstant || symbol->type->kind == Kind::Callable
            ? ast::Expr::ValueCategory::Value
            : ast::Expr::ValueCategory::Reference;
    return symbol->type;
}

ast::Type* SemanticTypeChecker::visit(
    ast::Expr &expression,
    ast::Expr::Unary &node,
    ast::Type*)
{ return typeUnary(expression, node); }

ast::Type* SemanticTypeChecker::visit(
    ast::Expr &expression,
    ast::Expr::Binary &node,
    ast::Type*)
{ return typeBinary(expression, node); }

ast::Type* SemanticTypeChecker::visit(
    ast::Expr &expression,
    ast::Expr::Call &node,
    ast::Type*)
{ return typeCall(expression, node); }

ast::Type* SemanticTypeChecker::visit(
    ast::Expr &expression,
    ast::Expr::Cast &node,
    ast::Type*)
{
    auto* target = resolveType(node.type, expression.source.Start);
    auto* source = typeExpression(node.operand);
    if (!target || !source) return nullptr;
    typeSyntaxExpressions(node.type);
    if (!checkConversion(
            node.operand,
            *target,
            node.isImplicit ? Conversion::Implicit : Conversion::Explicit))
        return nullptr;
    expression.isConstant = node.operand->isConstant;
    return target;
}

ast::Type* SemanticTypeChecker::visit(
    ast::Expr &expression,
    ast::Expr::Measure &node,
    ast::Type*)
{
    if (!node.operand) {
        diagnose(expression.source.Start, "measurement requires an operand");
        return nullptr;
    }
    auto errorBefore = errorCount;
    auto* operand = typeExpression(node.operand);
    if (!operand) {
        if (errorCount == errorBefore)
            diagnose(
                expression.source.Start,
                "measurement operand has no resolved type");
        return nullptr;
    }
    if (operand->kind != Kind::Qubit) {
        diagnose(
            expression.source.Start,
            "measurement requires quantum operands");
        return nullptr;
    }
    if (node.operand->category != ast::Expr::ValueCategory::Reference) {
        diagnose(
            expression.source.Start,
            "measurement requires a quantum reference");
        return nullptr;
    }
    if (operand->width || operand->element || operand->shape.size() > 1
        || (!operand->shape.empty() && !operand->shape[0])) {
        diagnose(
            expression.source.Start,
            "measurement requires a scalar qubit or a statically sized "
            "qubit register");
        return nullptr;
    }
    // A measurement yields a value snapshot, not a reference to its source.
    expression.category = ast::Expr::ValueCategory::Value;
    expression.isConstant = false;
    return context.addType(
        ast::Type{.kind = Kind::Bit, .shape = operand->shape});
}

ast::Type* SemanticTypeChecker::visit(
    ast::Expr &expression,
    ast::Expr::Index &node,
    ast::Type*)
{ return typeIndex(expression, node); }

ast::Type* SemanticTypeChecker::visit(
    ast::Expr &expression,
    ast::Expr::Range &node,
    ast::Type*)
{
    expression.isConstant = true;
    for (auto** bound : {&node.start, &node.step, &node.stop}) {
        if (!*bound) continue;
        auto* type = typeExpression(*bound);
        if (!type) return nullptr;
        if (!integer(*type)) {
            diagnose((*bound)->source.Start, "range bounds must be integers");
            return nullptr;
        }
        expression.isConstant &= (*bound)->isConstant;
    }
    return context.addType(
        ast::Type{
            .kind = Kind::Array,
            .element = scalar(Kind::Int),
            .shape = {std::nullopt}});
}

ast::Type* SemanticTypeChecker::visit(
    ast::Expr &expression,
    ast::Expr::Aggregate &node,
    ast::Type* expected)
{ return typeAggregate(expression, node, expected); }

ast::Type*
SemanticTypeChecker::typeExpression(ast::Expr*&expression, ast::Type* expected)
{
    if (!expression) {
        diagnose({}, "missing expression");
        return nullptr;
    }
    if (expression->type
        && expression->category != ast::Expr::ValueCategory::Unresolved)
        return expression->type;
    expression->category = ast::Expr::ValueCategory::Value;
    expression->isConstant = false;
    auto before = errorCount;
    expression->type = std::visit(
        [&](auto &node) { return visit(*expression, node, expected); },
        expression->payload);
    if (!expression->type && errorCount == before)
        diagnose(
            expression->source.Start,
            "expression has no supported resolved type");
    return expression->type;
}

} // namespace quantum::frontend::detail

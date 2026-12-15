//===---- ConstantEvaluator.cpp - QASM Constant Evaluation ----------===//
//
// @author  Lars Schütze (lars.schuetze@tu-dresden.de)
//===----------------------------------------------------------------------===//

#include "qasm/sema/ConstantEvaluator.h"

#include <algorithm>
#include <limits>
#include <llvm/ADT/STLExtras.h>
#include <llvm/Support/Error.h>

namespace quantum::frontend {

llvm::APInt ConstantEvaluator::normalize(llvm::APInt value)
{ return value.sextOrTrunc(std::max(2u, value.getSignificantBits())); }

std::optional<unsigned>
ConstantEvaluator::bitWidth(uint64_t width, llvm::SMLoc location)
{
    if (width > std::numeric_limits<unsigned>::max()) {
        diagnose(location, "integer constant is too large to evaluate");
        return std::nullopt;
    }
    return static_cast<unsigned>(width);
}

std::optional<llvm::APInt> ConstantEvaluator::multiply(
    const llvm::APInt &lhs,
    const llvm::APInt &rhs,
    llvm::SMLoc location)
{
    auto width =
        bitWidth(uint64_t(lhs.getBitWidth()) + rhs.getBitWidth(), location);
    if (!width) return std::nullopt;
    return normalize(lhs.sext(*width) * rhs.sext(*width));
}

std::optional<uint64_t> ConstantEvaluator::evaluateSize(ast::Expr &expression)
{
    auto value = evaluateInteger(expression);
    if (!value) return std::nullopt;
    if (value->isNegative() || value->isZero()) {
        diagnose(
            expression.source.Start,
            "widths and dimensions must be positive integers");
        return std::nullopt;
    }
    if (value->getActiveBits() > 63) {
        diagnose(
            expression.source.Start,
            "width or dimension exceeds the supported 64-bit size range");
        return std::nullopt;
    }
    return value->getZExtValue();
}

std::optional<llvm::APInt> ConstantEvaluator::evaluateBinary(
    ast::Expr::Operator op,
    ast::Expr* lhsExpression,
    ast::Expr* rhsExpression,
    llvm::SMLoc location)
{
    using Op = ast::Expr::Operator;
    if (!lhsExpression || !rhsExpression) {
        diagnose(location, "null operand in integer constant expression");
        return std::nullopt;
    }
    auto lhs = evaluateInteger(*lhsExpression);
    if (!lhs) return std::nullopt;
    auto rhs = evaluateInteger(*rhsExpression);
    if (!rhs) return std::nullopt;
    auto width = bitWidth(
        uint64_t(std::max(lhs->getBitWidth(), rhs->getBitWidth())) + 1,
        location);
    if (!width) return std::nullopt;
    auto left = lhs->sext(*width);
    auto right = rhs->sext(*width);
    switch (op) {
    case Op::Add: return normalize(left + right);
    case Op::Subtract: return normalize(left - right);
    case Op::Multiply: return multiply(*lhs, *rhs, location);
    case Op::Divide:
    case Op::Remainder:
        if (right.isZero()) {
            diagnose(location, "division by zero in integer size expression");
            return std::nullopt;
        }
        return normalize(
            op == Op::Divide ? left.sdiv(right) : left.srem(right));
    case Op::BitAnd: return normalize(left & right);
    case Op::BitOr: return normalize(left | right);
    case Op::BitXor: return normalize(left ^ right);
    case Op::ShiftLeft:
    case Op::ShiftRight:
    {
        if (right.isNegative() || right.getActiveBits() > 32) {
            diagnose(
                location,
                "invalid shift count in integer size expression");
            return std::nullopt;
        }
        auto count = static_cast<unsigned>(right.getZExtValue());
        if (op == Op::ShiftRight)
            return normalize(
                lhs->ashr(std::min(count, lhs->getBitWidth() - 1)));
        auto shiftedWidth =
            bitWidth(uint64_t(lhs->getBitWidth()) + count, location);
        if (!shiftedWidth) return std::nullopt;
        return normalize(lhs->sext(*shiftedWidth).shl(count));
    }
    case Op::Power:
    {
        if (right.isNegative() || right.getActiveBits() > 64) {
            diagnose(location, "invalid exponent in integer size expression");
            return std::nullopt;
        }
        uint64_t exponent = right.getZExtValue();
        llvm::APInt result(2, 1);
        auto base = *lhs;
        while (exponent) {
            if (exponent & 1) {
                auto product = multiply(result, base, location);
                if (!product) return std::nullopt;
                result = std::move(*product);
            }
            exponent >>= 1;
            if (exponent) {
                auto square = multiply(base, base, location);
                if (!square) return std::nullopt;
                base = std::move(*square);
            }
        }
        return result;
    }
    default:
        diagnose(location, "size expression must have an integer value");
        return std::nullopt;
    }
}

std::optional<llvm::APInt> ConstantEvaluator::normalizeOperation(
    ast::Expr &expression,
    std::optional<llvm::APInt> value)
{
    if (value && expression.type
        && expression.type->kind == ast::Type::Kind::UInt) {
        auto bits = value->sextOrTrunc(
            static_cast<unsigned>(expression.type->getScalarWidth()));
        return normalize(bits.zext(bits.getBitWidth() + 1));
    }
    return value;
}

std::optional<llvm::APInt>
ConstantEvaluator::evaluateInteger(ast::Expr &expression)
{
    return std::visit(
        [&](auto &node) { return evaluate(expression, node); },
        expression.payload);
}

std::optional<llvm::APInt>
ConstantEvaluator::evaluate(ast::Expr &expression, ast::Expr::Literal &node)
{
    auto location = expression.source.Start;
    if (node.kind != ast::Expr::LiteralKind::Integer) {
        diagnose(location, "size expression must have an integer value");
        return std::nullopt;
    }
    std::string spelling;
    for (char c : node.spelling)
        if (c != '_') spelling += c;
    llvm::StringRef digits(spelling);
    unsigned radix = 10;
    if (digits.consume_front("0x") || digits.consume_front("0X"))
        radix = 16;
    else if (digits.consume_front("0o"))
        radix = 8;
    else if (digits.consume_front("0b") || digits.consume_front("0B"))
        radix = 2;
    llvm::APInt value;
    if (digits.getAsInteger(radix, value)) {
        diagnose(location, "invalid integer literal");
        return std::nullopt;
    }
    auto width = bitWidth(uint64_t(value.getActiveBits()) + 1, location);
    if (!width) return std::nullopt;
    return normalize(value.zextOrTrunc(std::max(2u, *width)));
}

std::optional<llvm::APInt>
ConstantEvaluator::evaluate(ast::Expr &expression, ast::Expr::Name &)
{
    auto location = expression.source.Start;
    auto* symbol = expression.symbol;
    if (!symbol) return std::nullopt;
    if (auto entry = constants.find(symbol); entry != constants.end())
        return entry->second;
    auto* declaration = symbol->declaration
                            ? std::get_if<ast::Stmt::VariableDeclaration>(
                                  &symbol->declaration->payload)
                            : nullptr;
    if (!declaration || !declaration->initializer
        || (symbol->kind != ast::SymbolKind::Constant
            && !declaration->type.isConst)) {
        diagnose(
            location,
            "size expression requires a compile-time integer constant");
        return std::nullopt;
    }
    auto* type = symbol->type;
    if (!type) return std::nullopt;
    if (!type->shape.empty()
        || (type->kind != ast::Type::Kind::Int
            && type->kind != ast::Type::Kind::UInt)) {
        diagnose(
            location,
            "size expression requires a scalar integer constant");
        return std::nullopt;
    }
    if (!evaluating.insert(symbol).second) {
        diagnose(location, "cyclic integer constant definition");
        return std::nullopt;
    }
    auto value = evaluateInteger(*declaration->initializer);
    evaluating.erase(symbol);
    if (!value) return std::nullopt;
    bool unsignedType = type->kind == ast::Type::Kind::UInt;
    if ((unsignedType && value->isNegative())
        || (type->width
            && (unsignedType ? value->getActiveBits() > *type->width
                             : !value->isSignedIntN(
                                   static_cast<unsigned>(*type->width))))) {
        diagnose(location, "integer constant does not fit its declared type");
        return std::nullopt;
    }
    constants.try_emplace(symbol, *value);
    return value;
}

std::optional<llvm::APInt>
ConstantEvaluator::evaluate(ast::Expr &expression, ast::Expr::Cast &node)
{
    auto location = expression.source.Start;
    auto* type = resolveType(node.type, location);
    if (!type) return std::nullopt;
    if (type->kind != ast::Type::Kind::Int
        && type->kind != ast::Type::Kind::UInt) {
        diagnose(location, "size expression must have an integer value");
        return std::nullopt;
    }
    auto value = evaluateInteger(*node.operand);
    if (!value) return std::nullopt;
    auto bits =
        value->sextOrTrunc(static_cast<unsigned>(type->getScalarWidth()));
    if (type->kind == ast::Type::Kind::UInt)
        bits = bits.zext(bits.getBitWidth() + 1);
    return normalize(std::move(bits));
}

std::optional<llvm::APInt>
ConstantEvaluator::evaluate(ast::Expr &expression, ast::Expr::Call &node)
{
    auto location = expression.source.Start;
    auto* callee = node.callee ? node.callee->symbol : nullptr;
    if (callee && !callee->declaration && node.operands.empty()) {
        if ((callee->name == "pow" || callee->name == "mod")
            && node.arguments.size() == 2)
            return evaluateBinary(
                callee->name == "pow" ? ast::Expr::Operator::Power
                                      : ast::Expr::Operator::Remainder,
                node.arguments[0],
                node.arguments[1],
                location);
        if (callee->name == "sizeof" && !node.arguments.empty()
            && node.arguments.size() <= 2) {
            auto* source = node.arguments[0]->symbol;
            auto* type = source ? source->type : nullptr;
            llvm::APInt dimension(2, 0);
            if (node.arguments.size() == 2) {
                auto value = evaluateInteger(*node.arguments[1]);
                if (!value) return std::nullopt;
                dimension = std::move(*value);
            }
            if (!type || dimension.isNegative()
                || dimension.getActiveBits() > 64
                || dimension.getZExtValue() >= type->shape.size()) {
                diagnose(location, "invalid array dimension in sizeof");
                return std::nullopt;
            }
            auto extent = type->shape[dimension.getZExtValue()];
            if (!extent) {
                diagnose(location, "sizeof requires a statically known extent");
                return std::nullopt;
            }
            return llvm::APInt(65, *extent);
        }
    }
    diagnose(location, "unsupported compile-time integer size expression");
    return std::nullopt;
}

std::optional<llvm::APInt>
ConstantEvaluator::evaluate(ast::Expr &expression, ast::Expr::Unary &node)
{
    using Op = ast::Expr::Operator;
    auto location = expression.source.Start;
    if (!node.operand) {
        diagnose(location, "null operand in integer constant expression");
        return std::nullopt;
    }
    auto lhs = evaluateInteger(*node.operand);
    if (!lhs) return std::nullopt;
    auto op = node.op;
    auto value = [&]() -> std::optional<llvm::APInt> {
        if (op == Op::Plus) return lhs;
        if (op == Op::Minus) {
            auto width = bitWidth(uint64_t(lhs->getBitWidth()) + 1, location);
            if (!width) return std::nullopt;
            return normalize(-lhs->sext(*width));
        }
        diagnose(
            location,
            "unsupported unary operator in integer size expression");
        return std::nullopt;
    }();
    return normalizeOperation(expression, std::move(value));
}

std::optional<llvm::APInt>
ConstantEvaluator::evaluate(ast::Expr &expression, ast::Expr::Binary &node)
{
    return normalizeOperation(
        expression,
        evaluateBinary(node.op, node.lhs, node.rhs, expression.source.Start));
}

std::optional<llvm::APFloat>
ConstantEvaluator::floatingLiteral(ast::Expr &expression)
{
    if (auto* operation = std::get_if<ast::Expr::Unary>(&expression.payload)) {
        if (!operation->operand || operation->op != ast::Expr::Operator::Minus)
            return std::nullopt;
        auto value = floatingLiteral(*operation->operand);
        if (value) value->changeSign();
        return value;
    }
    auto* literal = std::get_if<ast::Expr::Literal>(&expression.payload);
    if (!literal || literal->kind != ast::Expr::LiteralKind::Real)
        return std::nullopt;
    std::string spelling;
    for (char c : literal->spelling)
        if (c != '_') spelling += c;
    llvm::APFloat value(llvm::APFloat::IEEEdouble());
    auto parsed =
        value.convertFromString(spelling, llvm::APFloat::rmNearestTiesToEven);
    if (!parsed) {
        llvm::consumeError(parsed.takeError());
        diagnose(expression.source.Start, "invalid floating-point literal");
        return std::nullopt;
    }
    return value;
}

bool ConstantEvaluator::canEvaluateInteger(const ast::Expr &expression)
{
    return std::visit(
        [&](const auto &node) { return supports(expression, node); },
        expression.payload);
}

bool ConstantEvaluator::supports(
    const ast::Expr &,
    const ast::Expr::Literal &node)
{ return node.kind == ast::Expr::LiteralKind::Integer; }

bool ConstantEvaluator::supports(
    const ast::Expr &,
    const ast::Expr::Unary &node)
{
    return node.operand
           && (node.op == ast::Expr::Operator::Plus
               || node.op == ast::Expr::Operator::Minus)
           && canEvaluateInteger(*node.operand);
}

bool ConstantEvaluator::supports(
    const ast::Expr &,
    const ast::Expr::Binary &node)
{
    using Op = ast::Expr::Operator;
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
    case Op::BitXor: break;
    default: return false;
    }
    return node.lhs && node.rhs && canEvaluateInteger(*node.lhs)
           && canEvaluateInteger(*node.rhs);
}

bool ConstantEvaluator::supports(const ast::Expr &, const ast::Expr::Cast &node)
{
    return node.operand
           && (node.type.kind == ast::Type::Kind::Int
               || node.type.kind == ast::Type::Kind::UInt)
           && canEvaluateInteger(*node.operand);
}

bool ConstantEvaluator::supports(
    const ast::Expr &expression,
    const ast::Expr::Call &node)
{
    auto* callee = node.callee ? node.callee->symbol : nullptr;
    if (!callee || callee->declaration || !expression.isConstant) return false;
    if (callee->name == "sizeof") return true;
    return (callee->name == "mod" || callee->name == "pow")
           && llvm::all_of(node.arguments, [](auto* arg) {
                  return arg && canEvaluateInteger(*arg);
              });
}

bool ConstantEvaluator::supports(
    const ast::Expr &expression,
    const ast::Expr::Name &)
{
    auto* symbol = expression.symbol;
    auto* declaration = symbol && symbol->declaration
                            ? std::get_if<ast::Stmt::VariableDeclaration>(
                                  &symbol->declaration->payload)
                            : nullptr;
    return declaration && declaration->initializer && expression.isConstant
           && canEvaluateInteger(*declaration->initializer);
}

} // namespace quantum::frontend

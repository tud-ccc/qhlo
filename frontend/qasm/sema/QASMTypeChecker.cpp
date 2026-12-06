//===---- QASMTypeChecker.cpp - Shared QASM Semantic Analysis
//--------------===//
//
// @author  Lars Schütze (lars.schuetze@tu-dresden.de)
//===----------------------------------------------------------------------===//

#include "qasm/sema/QASMTypeChecker.h"

#include "qasm/ast/QASMAST.h"
#include "qasm/ast/QASMASTWalk.h"
#include "qasm/sema/QASMConstantEvaluator.h"

#include <algorithm>
#include <llvm/ADT/APFloat.h>
#include <llvm/ADT/APInt.h>
#include <llvm/ADT/APSInt.h>
#include <llvm/ADT/STLExtras.h>
#include <llvm/ADT/Twine.h>
#include <llvm/Support/SaveAndRestore.h>

namespace quantum::frontend {
namespace {

using Kind = ast::Type::Kind;

bool integer(const ast::Type &type)
{
    return type.shape.empty()
           && (type.kind == Kind::Int || type.kind == Kind::UInt);
}

bool numeric(const ast::Type &type)
{
    return type.shape.empty()
           && (integer(type) || type.kind == Kind::Float
               || type.kind == Kind::Complex || type.kind == Kind::Bool);
}

bool boolean(const ast::Type &type)
{
    return type.shape.empty()
           && (type.kind == Kind::Bool || type.kind == Kind::Bit);
}

bool sameType(const ast::Type &lhs, const ast::Type &rhs)
{
    if (lhs.kind != rhs.kind || lhs.width != rhs.width
        || lhs.shape != rhs.shape)
        return false;
    if (bool(lhs.element) != bool(rhs.element)) return false;
    if (lhs.element && !sameType(*lhs.element, *rhs.element)) return false;
    if (lhs.parameters.size() != rhs.parameters.size()
        || lhs.directions != rhs.directions)
        return false;
    for (size_t i = 0; i < lhs.parameters.size(); ++i)
        if (!sameType(*lhs.parameters[i], *rhs.parameters[i])) return false;
    return bool(lhs.result) == bool(rhs.result)
           && (!lhs.result || sameType(*lhs.result, *rhs.result));
}

std::optional<uint64_t> commonWidth(
    std::optional<uint64_t> lhs,
    std::optional<uint64_t> rhs,
    uint64_t defaultWidth)
{
    auto width =
        std::max(lhs.value_or(defaultWidth), rhs.value_or(defaultWidth));
    if ((!lhs || !rhs) && width == defaultWidth) return std::nullopt;
    return width;
}

bool isEqualityOperator(ast::Expr::Operator op)
{
    return op == ast::Expr::Operator::Equal
           || op == ast::Expr::Operator::NotEqual;
}

bool isComparisonOperator(ast::Expr::Operator op)
{
    using Op = ast::Expr::Operator;
    return isEqualityOperator(op) || op == Op::Less || op == Op::LessEqual
           || op == Op::Greater || op == Op::GreaterEqual;
}

bool isBitwiseOperator(ast::Expr::Operator op)
{
    using Op = ast::Expr::Operator;
    return op == Op::BitAnd || op == Op::BitOr || op == Op::BitXor;
}

class SemanticTypeChecker {
    ast::ASTContext &context;
    ast::CompilationUnit* unit = nullptr;
    bool hadError = false;
    bool sizeExpression = false;
    unsigned errorCount = 0;
    QASMConstantEvaluator constantEvaluator;

    void diagnose(llvm::SMLoc location, const llvm::Twine &message)
    {
        if (!location.isValid())
            location = llvm::SMLoc::getFromPointer(
                context.sources.getMemoryBuffer(unit->sourceBuffer)
                    ->getBufferStart());
        context.sources.PrintMessage(
            location,
            llvm::SourceMgr::DK_Error,
            message);
        hadError = true;
        ++errorCount;
    }

    ast::Type* resolveType(
        ast::TypeSyntax &syntax,
        llvm::SMLoc location,
        bool allowVoid = false)
    {
        ast::Type type;
        type.kind = syntax.kind;
        if (type.kind == Kind::Angle) {
            diagnose(location, "angle types are not supported yet");
            return nullptr;
        }
        if (type.kind == Kind::Callable
            || (type.kind == Kind::Void && !allowVoid)) {
            diagnose(location, "unsupported declaration type");
            return nullptr;
        }
        bool sizedScalar = type.kind == Kind::Int || type.kind == Kind::UInt
                           || type.kind == Kind::Float;
        if (syntax.width) {
            if (!sizedScalar) {
                diagnose(location, "this type does not accept a scalar width");
                return nullptr;
            }
            auto width = constantEvaluator.evaluateSize(*syntax.width);
            if (!width) return nullptr;
            // MLIR's builtin integer type has a 24-bit width field.
            if (type.kind != Kind::Float && *width > (1u << 24) - 1) {
                diagnose(
                    syntax.width->source.Start,
                    "integer width is not supported by MLIR");
                return nullptr;
            }
            if (type.kind == Kind::Float && *width != 16 && *width != 32
                && *width != 64 && *width != 128) {
                diagnose(
                    syntax.width->source.Start,
                    "unsupported floating-point width; expected 16, 32, 64 or "
                    "128");
                return nullptr;
            }
            type.width = *width;
        }
        bool registerType = type.kind == Kind::Qubit || type.kind == Kind::Bit;
        if ((!registerType && type.kind != Kind::Array
             && !syntax.dimensions.empty())
            || (registerType && syntax.dimensions.size() > 1)) {
            diagnose(location, "invalid dimensions for this type");
            return nullptr;
        }
        for (auto* dimension : syntax.dimensions) {
            auto size = constantEvaluator.evaluateSize(*dimension);
            if (!size) return nullptr;
            type.shape.push_back(*size);
        }
        if (type.kind == Kind::Array) {
            if (!syntax.element || syntax.dimensions.empty()) {
                diagnose(
                    location,
                    "array type requires an element type and dimensions");
                return nullptr;
            }
            type.element = resolveType(*syntax.element, location);
            if (!type.element) return nullptr;
            auto element = type.element->kind;
            if (!type.element->shape.empty()
                || (element != Kind::Bool && element != Kind::Int
                    && element != Kind::UInt && element != Kind::Float
                    && element != Kind::Complex)) {
                diagnose(location, "unsupported array element type");
                return nullptr;
            }
        } else if (type.kind == Kind::Complex) {
            ast::TypeSyntax defaultElement;
            defaultElement.kind = Kind::Float;
            type.element = resolveType(
                syntax.element ? *syntax.element : defaultElement,
                location);
            if (!type.element) return nullptr;
            if (type.element->kind != Kind::Float
                || !type.element->shape.empty()) {
                diagnose(
                    location,
                    "complex component type must be a scalar float");
                return nullptr;
            }
        } else if (syntax.element) {
            diagnose(location, "this type does not accept an element type");
            return nullptr;
        }
        return context.addType(std::move(type));
    }

    enum class Conversion {
        Explicit,
        Implicit,
        Assignment,
        Promotion,
        ConstantInitializer
    };

    ast::Type* scalar(Kind kind, std::optional<uint64_t> width = {})
    { return context.addType(ast::Type{.kind = kind, .width = width}); }

    ast::Type* commonNumeric(ast::Type &lhs, ast::Type &rhs)
    {
        if (!numeric(lhs) || !numeric(rhs)) return nullptr;
        if (lhs.kind == Kind::Complex || rhs.kind == Kind::Complex) {
            auto* left = lhs.kind == Kind::Complex ? lhs.element : &lhs;
            auto* right = rhs.kind == Kind::Complex ? rhs.element : &rhs;
            auto* element = commonNumeric(*left, *right);
            if (!element || element->kind != Kind::Float) return nullptr;
            return context.addType(
                ast::Type{.kind = Kind::Complex, .element = element});
        }
        if (lhs.kind == Kind::Float || rhs.kind == Kind::Float) {
            if (lhs.kind != Kind::Float) return &rhs;
            if (rhs.kind != Kind::Float) return &lhs;
            return scalar(
                Kind::Float,
                commonWidth(
                    lhs.width,
                    rhs.width,
                    ast::Type::defaultFloatWidth));
        }
        auto promote = [](ast::Type type) {
            if (type.kind == Kind::Bool
                || type.getScalarWidth() < ast::Type::defaultIntegerWidth) {
                type.kind = Kind::Int;
                type.width.reset();
            }
            return type;
        };
        auto left = promote(lhs), right = promote(rhs);
        if (left.kind == right.kind)
            return scalar(
                left.kind,
                commonWidth(
                    left.width,
                    right.width,
                    ast::Type::defaultIntegerWidth));
        auto &signedType = left.kind == Kind::Int ? left : right;
        auto &unsignedType = left.kind == Kind::UInt ? left : right;
        auto &result =
            signedType.getScalarWidth() > unsignedType.getScalarWidth()
                ? signedType
                : unsignedType;
        return scalar(result.kind, result.width);
    }

    ast::TypeSyntax syntaxFor(const ast::Type &type)
    {
        ast::TypeSyntax syntax;
        syntax.kind = type.kind;
        auto literal = [&](uint64_t value) {
            auto* expression = context.addExpr(
                ast::Expr{
                    ast::Expr::Literal{
                                       ast::Expr::LiteralKind::Integer,
                                       std::to_string(value)}
            });
            expression->type = scalar(Kind::UInt, 64);
            expression->category = ast::Expr::ValueCategory::Value;
            expression->isConstant = true;
            return expression;
        };
        if (type.width) syntax.width = literal(*type.width);
        for (auto extent : type.shape) {
            assert(extent && "cast syntax requires a static shape");
            syntax.dimensions.push_back(literal(*extent));
        }
        if (type.element)
            syntax.element = context.addTypeSyntax(syntaxFor(*type.element));
        return syntax;
    }

    bool canConvert(
        const ast::Type &source,
        const ast::Type &target,
        Conversion mode)
    {
        if (sameType(source, target))
            return source.kind != Kind::Qubit && source.kind != Kind::Callable;
        if (source.kind == Kind::Array || target.kind == Kind::Array)
            return mode == Conversion::Explicit && source.kind == Kind::Array
                   && target.kind == Kind::Array && source.shape == target.shape
                   && canConvert(*source.element, *target.element, mode);
        if (numeric(source) && numeric(target)) {
            if (source.kind == Kind::Complex && target.kind != Kind::Complex)
                return false;
            if (mode != Conversion::Promotion
                && mode != Conversion::ConstantInitializer)
                return true;
            if (target.kind == Kind::Complex) {
                auto* component =
                    source.kind == Kind::Complex ? source.element : &source;
                return canConvert(*component, *target.element, mode);
            }
            if (source.kind == Kind::Float && target.kind != Kind::Float)
                return false;
            if (target.kind == Kind::Float && source.kind != Kind::Float)
                return true;
            auto width = [](const ast::Type &type) {
                return type.kind == Kind::Bool ? uint64_t(1)
                                               : type.getScalarWidth();
            };
            return width(source) <= width(target);
        }
        if (boolean(source) && boolean(target)) return true;
        if (mode != Conversion::Explicit) return false;
        if (source.kind == Kind::Bit && target.kind == Kind::Bool) return true;
        auto bitWidth = [](const ast::Type &type) -> std::optional<uint64_t> {
            if (type.kind != Kind::Bit || type.shape.size() > 1) return {};
            return type.shape.empty() ? std::optional<uint64_t>(1)
                                      : type.shape[0];
        };
        if (source.kind == Kind::Bool && target.kind == Kind::Bit)
            return bitWidth(target) == 1;
        if (integer(source) && target.kind == Kind::Bit)
            return source.width && source.width == bitWidth(target);
        if (source.kind == Kind::Bit && integer(target))
            return target.width && target.width == bitWidth(source);
        return false;
    }

    bool
    checkConversion(ast::Expr* expression, ast::Type &target, Conversion mode)
    {
        auto* source = expression->type;
        if (!source) return false;
        bool literalBit =
            target.kind == Kind::Bit && target.shape.empty() && integer(*source)
            && expression->isConstant
            && QASMConstantEvaluator::canEvaluateInteger(*expression);
        if (literalBit) {
            auto value = constantEvaluator.evaluateInteger(*expression);
            if (!value) return false;
            literalBit = !value->isNegative() && value->getActiveBits() <= 1;
        }
        bool constantIntegerInitializer =
            mode == Conversion::ConstantInitializer && integer(target)
            && integer(*source) && expression->isConstant
            && QASMConstantEvaluator::canEvaluateInteger(*expression);
        bool constantFloatLiteral =
            mode == Conversion::ConstantInitializer
            && target.kind == Kind::Float && source->kind == Kind::Float
            && constantEvaluator.floatingLiteral(*expression).has_value();
        if (!literalBit && !constantIntegerInitializer && !constantFloatLiteral
            && !canConvert(*source, target, mode)) {
            diagnose(
                expression->source.Start,
                mode == Conversion::Explicit
                    ? "invalid explicit cast"
                    : "incompatible implicit conversion");
            return false;
        }
        if ((mode == Conversion::Assignment
             || mode == Conversion::ConstantInitializer)
            && integer(target) && expression->isConstant && integer(*source)
            && QASMConstantEvaluator::canEvaluateInteger(*expression)) {
            auto value = constantEvaluator.evaluateInteger(*expression);
            if (!value) return false;
            bool fits =
                target.kind == Kind::UInt
                    ? !value->isNegative()
                          && value->getActiveBits() <= target.getScalarWidth()
                    : value->isSignedIntN(
                          static_cast<unsigned>(target.getScalarWidth()));
            if (!fits) {
                diagnose(
                    expression->source.Start,
                    "integer initializer is outside the declared type's range");
                return false;
            }
        }
        if ((mode == Conversion::Assignment
             || mode == Conversion::ConstantInitializer)
            && expression->isConstant && source->kind == Kind::Float) {
            auto before = errorCount;
            auto value = constantEvaluator.floatingLiteral(*expression);
            if (errorCount != before) return false;
            if (value && integer(target)) {
                llvm::APSInt converted(
                    static_cast<unsigned>(target.getScalarWidth()),
                    target.kind == Kind::UInt);
                bool exact;
                auto status = value->convertToInteger(
                    converted,
                    llvm::APFloat::rmTowardZero,
                    &exact);
                if (status & llvm::APFloat::opInvalidOp) {
                    diagnose(
                        expression->source.Start,
                        "floating-point initializer is outside the integer "
                        "type's range");
                    return false;
                }
            } else if (value && target.kind == Kind::Float) {
                const auto &semantics = target.getScalarWidth() == 16
                                            ? llvm::APFloat::IEEEhalf()
                                        : target.getScalarWidth() == 32
                                            ? llvm::APFloat::IEEEsingle()
                                        : target.getScalarWidth() == 64
                                            ? llvm::APFloat::IEEEdouble()
                                            : llvm::APFloat::IEEEquad();
                bool losesInfo;
                auto status = value->convert(
                    semantics,
                    llvm::APFloat::rmNearestTiesToEven,
                    &losesInfo);
                if (!value->isFinite()
                    || (status & llvm::APFloat::opOverflow)) {
                    diagnose(
                        expression->source.Start,
                        "floating-point initializer is outside the declared "
                        "type's range");
                    return false;
                }
            }
        }
        return true;
    }

    bool convert(ast::Expr*&expression, ast::Type &target, Conversion mode)
    {
        if (!checkConversion(expression, target, mode)) return false;
        auto* source = expression->type;
        if (sameType(*source, target)) return true;
        auto* cast = context.addExpr(
            ast::Expr{
                ast::Expr::Cast{syntaxFor(target), expression, true},
                expression->source
        });
        cast->type = &target;
        cast->category = ast::Expr::ValueCategory::Value;
        cast->isConstant = expression->isConstant;
        expression = cast;
        return true;
    }

    bool checkConstantOperation(ast::Expr &expression, ast::Type &type)
    {
        if (!integer(type) || !expression.isConstant
            || !QASMConstantEvaluator::canEvaluateInteger(expression))
            return true;
        llvm::SaveAndRestore guard(expression.type, &type);
        auto value = constantEvaluator.evaluateInteger(expression);
        if (!value) return false;
        if (type.kind == Kind::Int
            && !value->isSignedIntN(
                static_cast<unsigned>(type.getScalarWidth()))) {
            diagnose(
                expression.source.Start,
                "constant integer operation overflows its type");
            return false;
        }
        return true;
    }

    ast::Type* typeUnary(ast::Expr &expression, ast::Expr::Unary &node)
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
        if (node.op == Op::BitNot
            && (integer(*lhs) || lhs->kind == Kind::Bit)) {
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

    ast::Type* typeBooleanBinary(ast::Expr::Binary &node)
    {
        auto* result = scalar(Kind::Bool);
        if (!convert(node.lhs, *result, Conversion::Promotion)
            || !convert(node.rhs, *result, Conversion::Promotion))
            return nullptr;
        return result;
    }

    ast::Type* typeShift(ast::Expr &expression, ast::Expr::Binary &node)
    {
        auto* lhs = node.lhs->type;
        auto* rhs = node.rhs->type;
        if ((!integer(*lhs) && lhs->kind != Kind::Bit) || !integer(*rhs)) {
            diagnose(expression.source.Start, "invalid shift operand types");
            return nullptr;
        }
        if (integer(*lhs) && !lhs->width && !node.lhs->isConstant) {
            diagnose(
                expression.source.Start,
                "bit shifts require an explicit integer width");
            return nullptr;
        }
        if (node.rhs->isConstant
            && QASMConstantEvaluator::canEvaluateInteger(*node.rhs)) {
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

    ast::Type* typeBitBinary(ast::Expr &expression, ast::Expr::Binary &node)
    {
        auto* lhs = node.lhs->type;
        auto* rhs = node.rhs->type;
        bool bitwise = isBitwiseOperator(node.op);
        bool comparison = isComparisonOperator(node.op);
        if (lhs->kind == Kind::Bit && sameType(*lhs, *rhs)
            && (bitwise || comparison))
            return comparison ? scalar(Kind::Bool) : lhs;
        diagnose(expression.source.Start, "incompatible bit-register operands");
        return nullptr;
    }

    ast::Type* typeNumericBinary(ast::Expr &expression, ast::Expr::Binary &node)
    {
        using Op = ast::Expr::Operator;
        auto* lhs = node.lhs->type;
        auto* rhs = node.rhs->type;
        bool equality = isEqualityOperator(node.op);
        bool comparison = isComparisonOperator(node.op);
        bool bitwise = isBitwiseOperator(node.op);
        auto* common = commonNumeric(*lhs, *rhs);
        if (!common
            || (!equality && comparison && common->kind == Kind::Complex)
            || ((bitwise || node.op == Op::Remainder) && !integer(*common))) {
            diagnose(
                expression.source.Start,
                "invalid operand types for binary operator");
            return nullptr;
        }
        if (bitwise && !common->width) {
            diagnose(
                expression.source.Start,
                "bitwise operations require an explicit integer width");
            return nullptr;
        }
        if (!convert(node.lhs, *common, Conversion::Promotion)
            || !convert(node.rhs, *common, Conversion::Promotion))
            return nullptr;
        if ((node.op == Op::Divide || node.op == Op::Remainder) && integer(*rhs)
            && node.rhs->isConstant
            && QASMConstantEvaluator::canEvaluateInteger(*node.rhs)) {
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

    ast::Type* typeBinary(ast::Expr &expression, ast::Expr::Binary &node)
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
        if (!typeExpression(node.lhs) || !typeExpression(node.rhs))
            return nullptr;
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

    bool checkBuiltinArity(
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

    ast::Type* typeSizeof(ast::Expr &expression, ast::Expr::Call &call)
    {
        if (call.arguments.empty() || call.arguments.size() > 2) {
            diagnose(
                expression.source.Start,
                "sizeof requires one or two arguments");
            return nullptr;
        }
        auto* type = call.arguments[0]->type;
        if (type->shape.empty()
            || (call.arguments.size() == 2
                && !integer(*call.arguments[1]->type))) {
            diagnose(expression.source.Start, "invalid sizeof operands");
            return nullptr;
        }
        expression.isConstant =
            call.arguments.size() == 1 || call.arguments[1]->isConstant;
        if (expression.isConstant
            && !constantEvaluator.evaluateInteger(expression))
            return nullptr;
        return scalar(Kind::UInt);
    }

    ast::Type*
    typeComplexComponent(ast::Expr &expression, ast::Expr::Call &call)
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

    ast::Type* typeBitFunction(
        ast::Expr &expression,
        ast::Expr::Call &call,
        llvm::StringRef name)
    {
        if (!checkBuiltinArity(expression, call, name == "popcount" ? 1 : 2))
            return nullptr;
        auto* type = call.arguments[0]->type;
        if ((type->kind != Kind::Bit && type->kind != Kind::UInt)
            || (type->kind == Kind::UInt && !type->width)
            || (call.arguments.size() == 2
                && !integer(*call.arguments[1]->type))) {
            diagnose(
                expression.source.Start,
                "invalid bit-function argument types");
            return nullptr;
        }
        return name == "popcount" ? scalar(Kind::UInt) : type;
    }

    ast::Type* typeBinaryMathFunction(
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
            if (!convert(argument, *result, Conversion::Promotion))
                return nullptr;
        return result;
    }

    ast::Type* typeUnaryMathFunction(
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

    ast::Type* typeBuiltinCall(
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
        expression.isConstant = llvm::all_of(call.arguments, [](auto* arg) {
            return arg->isConstant;
        });
        if (name == "sizeof") return typeSizeof(expression, call);
        if (name == "real" || name == "imag")
            return typeComplexComponent(expression, call);
        if (name == "popcount" || name == "rotl" || name == "rotr")
            return typeBitFunction(expression, call, name);
        if (name == "mod" || name == "pow")
            return typeBinaryMathFunction(expression, call, name);
        return typeUnaryMathFunction(expression, call, name);
    }

    ast::Type* typeCall(ast::Expr &expression, ast::Expr::Call &call)
    {
        if (!typeExpression(call.callee)) return nullptr;
        for (auto*&arg : call.arguments)
            if (!typeExpression(arg)) return nullptr;
        for (auto*&operand : call.operands)
            if (!typeExpression(operand)) return nullptr;
        auto* callee = call.callee->symbol;
        if (callee && !callee->declaration
            && callee->kind == ast::SymbolKind::Extern) {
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
        for (size_t i = 0; i < arguments.size(); ++i) {
            auto*&arg = *arguments[i];
            auto* formal = signature->parameters[i];
            auto direction = signature->directions[i];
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
                        && arg->category
                               != ast::Expr::ValueCategory::MutableStorage
                        && formal->kind != Kind::Qubit)) {
                    diagnose(
                        arg->source.Start,
                        "incompatible reference argument");
                    return nullptr;
                }
            } else if (!convert(arg, *formal, Conversion::Promotion))
                return nullptr;
        }
        expression.isConstant = false;
        return signature->result;
    }
    std::optional<int64_t> constantIndex(ast::Expr &expression)
    {
        if (!expression.isConstant) return std::nullopt;
        if (!QASMConstantEvaluator::canEvaluateInteger(expression)) {
            diagnose(
                expression.source.Start,
                "constant index expression is not supported yet");
            return std::nullopt;
        }
        auto value = constantEvaluator.evaluateInteger(expression);
        if (!value) return std::nullopt;
        if (!value->isSignedIntN(64)) {
            diagnose(
                expression.source.Start,
                "index exceeds the supported range");
            return std::nullopt;
        }
        return value->getSExtValue();
    }

    std::optional<uint64_t> selectionSize(ast::Expr &selector, uint64_t extent)
    {
        auto normalizeIndex = [&](int64_t index) -> std::optional<uint64_t> {
            if (index < 0) index += static_cast<int64_t>(extent);
            if (index < 0 || uint64_t(index) >= extent) {
                diagnose(
                    selector.source.Start,
                    "index is outside the source extent");
                return {};
            }
            return static_cast<uint64_t>(index);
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
            auto start = normalizeIndex(first), stop = normalizeIndex(last);
            if (!start || !stop) return {};
            if ((step > 0 && *start > *stop) || (step < 0 && *start < *stop)) {
                diagnose(
                    selector.source.Start,
                    "register selection cannot be empty");
                return {};
            }
            uint64_t distance = step > 0 ? *stop - *start : *start - *stop;
            uint64_t magnitude =
                step > 0 ? uint64_t(step) : uint64_t(0) - uint64_t(step);
            return distance / magnitude + 1;
        }
        if (auto* set = std::get_if<ast::Expr::Aggregate>(&selector.payload)) {
            if (set->kind != ast::Expr::Aggregate::Kind::Set
                || !selector.isConstant)
                return {};
            for (auto* element : set->elements) {
                auto index = constantIndex(*element);
                if (!index || !normalizeIndex(*index)) return {};
            }
            return set->elements.size();
        }
        if (selector.isConstant) {
            auto index = constantIndex(selector);
            if (!index || !normalizeIndex(*index)) return {};
        }
        return 1;
    }

    ast::Type* typeIndex(ast::Expr &expression, ast::Expr::Index &index)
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
        if (index.selectors.empty()
            || index.selectors.size() > dimensions.size()) {
            diagnose(
                expression.source.Start,
                "wrong number of index selectors");
            return nullptr;
        }
        std::vector<std::optional<uint64_t>> resultShape;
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
            auto size = dimensions[i] ? selectionSize(*selector, *dimensions[i])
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

    ast::Type* typeArrayInitializer(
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
        expression.isConstant = llvm::all_of(
            aggregate.elements,
            [](auto* child) { return child->isConstant; });
        return expected;
    }

    /// Uses typed, nonempty elements.
    ast::Type*
    typeConcatenation(ast::Expr &expression, ast::Expr::Aggregate &aggregate)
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
            if (!count)
                known = false;
            else if (*count > uint64_t(INT64_MAX) - extent) {
                diagnose(
                    child->source.Start,
                    "concatenated extent exceeds the supported size range");
                return nullptr;
            } else
                extent += *count;
            mutableStorage &=
                child->category == ast::Expr::ValueCategory::MutableStorage;
        }
        result.shape[0] =
            known ? std::optional<uint64_t>(extent) : std::nullopt;
        if (result.kind != Kind::Array)
            expression.category = mutableStorage
                                      ? ast::Expr::ValueCategory::MutableStorage
                                      : ast::Expr::ValueCategory::Reference;
        return context.addType(std::move(result));
    }

    /// Infers a common type for typed, nonempty array or integer-set elements.
    ast::Type* typeInferredAggregate(ast::Expr::Aggregate &aggregate)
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
            if (!convert(child, *element, Conversion::Promotion))
                return nullptr;
        auto shape =
            std::vector<std::optional<uint64_t>>{aggregate.elements.size()};
        auto* base = element;
        if (element->kind == Kind::Array) {
            shape.insert(
                shape.end(),
                element->shape.begin(),
                element->shape.end());
            base = element->element;
        }
        return context.addType(
            ast::Type{
                .kind = Kind::Array,
                .element = base,
                .shape = std::move(shape)});
    }

    ast::Type* typeAggregate(
        ast::Expr &expression,
        ast::Expr::Aggregate &aggregate,
        ast::Type* expected)
    {
        using Aggregate = ast::Expr::Aggregate;
        if (aggregate.elements.empty()) {
            diagnose(
                expression.source.Start,
                "empty aggregate is not supported");
            return nullptr;
        }
        if (aggregate.kind == Aggregate::Kind::Array && expected
            && expected->kind == Kind::Array)
            return typeArrayInitializer(expression, aggregate, expected);
        for (auto*&child : aggregate.elements)
            if (!typeExpression(child)) return nullptr;
        expression.isConstant = llvm::all_of(
            aggregate.elements,
            [](auto* child) { return child->isConstant; });
        if (aggregate.kind == Aggregate::Kind::Concat)
            return typeConcatenation(expression, aggregate);
        return typeInferredAggregate(aggregate);
    }

    ast::Type*
    visit(ast::Expr &expression, ast::Expr::Literal &node, ast::Type*)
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
            return context.addType(
                ast::Type{.kind = Kind::Bit, .shape = {count}});
        }
        }
        return nullptr;
    }

    ast::Type* visit(ast::Expr &expression, ast::Expr::Name &node, ast::Type*)
    {
        auto* symbol = expression.symbol;
        if (!symbol) return nullptr;
        if (symbol->kind == ast::SymbolKind::Gate && !symbol->declaration) {
            diagnose(expression.source.Start, "gate has no declaration");
            return nullptr;
        }
        if (!symbol->type && !symbol->declaration) {
            symbol->type = symbol->kind == ast::SymbolKind::Constant
                               ? scalar(Kind::Float, 64)
                           : symbol->kind == ast::SymbolKind::Variable
                               ? scalar(Kind::Qubit)
                               : scalar(Kind::Callable);
        }
        if (!symbol->type) {
            diagnose(
                expression.source.Start,
                "identifier has no resolved type");
            return nullptr;
        }
        expression.isConstant = symbol->kind == ast::SymbolKind::Constant;
        if (auto* declaration = symbol->declaration
                                    ? std::get_if<ast::Stmt::Declaration>(
                                          &symbol->declaration->payload)
                                    : nullptr)
            expression.isConstant |= declaration->type.isConst;
        expression.category =
            symbol->type->kind == Kind::Qubit
                ? ast::Expr::ValueCategory::Reference
            : symbol->isMutable ? ast::Expr::ValueCategory::MutableStorage
            : expression.isConstant || symbol->type->kind == Kind::Callable
                ? ast::Expr::ValueCategory::Value
                : ast::Expr::ValueCategory::Reference;
        return symbol->type;
    }

    ast::Type* visit(ast::Expr &expression, ast::Expr::Unary &node, ast::Type*)
    { return typeUnary(expression, node); }

    ast::Type* visit(ast::Expr &expression, ast::Expr::Binary &node, ast::Type*)
    { return typeBinary(expression, node); }

    ast::Type* visit(ast::Expr &expression, ast::Expr::Call &node, ast::Type*)
    { return typeCall(expression, node); }

    ast::Type* visit(ast::Expr &expression, ast::Expr::Cast &node, ast::Type*)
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

    ast::Type*
    visit(ast::Expr &expression, ast::Expr::Measure &node, ast::Type*)
    {
        auto* operand = typeExpression(node.operand);
        if (!operand) return nullptr;
        if (operand->kind != Kind::Qubit) {
            diagnose(
                expression.source.Start,
                "measurement requires quantum operands");
            return nullptr;
        }
        return context.addType(
            ast::Type{.kind = Kind::Bit, .shape = operand->shape});
    }

    ast::Type* visit(ast::Expr &expression, ast::Expr::Index &node, ast::Type*)
    { return typeIndex(expression, node); }

    ast::Type* visit(ast::Expr &expression, ast::Expr::Range &node, ast::Type*)
    {
        expression.isConstant = true;
        for (auto** bound : {&node.start, &node.step, &node.stop}) {
            if (!*bound) continue;
            auto* type = typeExpression(*bound);
            if (!type) return nullptr;
            if (!integer(*type)) {
                diagnose(
                    (*bound)->source.Start,
                    "range bounds must be integers");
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

    ast::Type* visit(
        ast::Expr &expression,
        ast::Expr::Aggregate &node,
        ast::Type* expected)
    { return typeAggregate(expression, node, expected); }

    ast::Type*
    typeExpression(ast::Expr*&expression, ast::Type* expected = nullptr)
    {
        if (!expression) return nullptr;
        if (expression->type
            && expression->category != ast::Expr::ValueCategory::Unresolved)
            return expression->type;
        expression->category = ast::Expr::ValueCategory::Value;
        expression->isConstant = false;
        expression->type = std::visit(
            [&](auto &node) { return visit(*expression, node, expected); },
            expression->payload);
        return expression->type;
    }

    void typeSyntaxExpressions(ast::TypeSyntax &syntax)
    {
        llvm::SaveAndRestore guard(sizeExpression, true);
        ast::walkChildren(syntax, [&](ast::Expr*&child) {
            if (child) typeExpression(child);
        });
    }

    bool validateGateBody(ast::Stmt* statement, ast::Symbol* gate)
    {
        if (!statement) {
            diagnose({}, "missing statement in gate body");
            return false;
        }
        if (auto* block = std::get_if<ast::Stmt::Block>(&statement->payload)) {
            for (auto* child : block->statements)
                if (!validateGateBody(child, gate)) return false;
            return true;
        }
        if (auto* call = std::get_if<ast::Stmt::Gate>(&statement->payload)) {
            if (call->callee && call->callee->symbol == gate) {
                diagnose(
                    statement->source.Start,
                    "recursive gate definitions are not supported");
                return false;
            }
            return true;
        }
        if (std::holds_alternative<ast::Stmt::Control>(statement->payload)) {
            diagnose(
                statement->source.Start,
                "gate-body control flow validation is not implemented yet");
            return false;
        }
        if (auto* action = std::get_if<ast::Stmt::Action>(&statement->payload);
            action && action->kind == ast::Stmt::Action::Kind::Barrier)
            return true;
        diagnose(
            statement->source.Start,
            "statement is not supported in a gate body");
        return false;
    }

    bool validateGate(ast::Stmt &statement, ast::Stmt::Declaration &gate)
    {
        if (!gate.scope || !gate.scope->parent
            || gate.scope->parent->kind != ast::Scope::Kind::Global) {
            diagnose(
                statement.source.Start,
                "gate declarations require global scope");
            return false;
        }
        if (gate.type.kind != Kind::Void || gate.type.width || gate.type.element
            || !gate.type.dimensions.empty() || gate.type.isConst
            || gate.type.direction != ast::Direction::None
            || gate.initializer) {
            diagnose(
                statement.source.Start,
                "gate requires a void result and no initializer");
            return false;
        }
        if (gate.primitive) {
            if (gate.body) {
                diagnose(
                    statement.source.Start,
                    "language primitive cannot have a source body");
                return false;
            }
        } else if (
            !gate.body
            || !std::holds_alternative<ast::Stmt::Block>(gate.body->payload)) {
            diagnose(
                statement.source.Start,
                "gate definition requires a block body");
            return false;
        }
        bool quantum = false;
        for (auto* parameter : gate.parameters) {
            auto* formal =
                parameter
                    ? std::get_if<ast::Stmt::Declaration>(&parameter->payload)
                    : nullptr;
            if (!formal || formal->kind != ast::SymbolKind::Variable
                || formal->initializer || formal->body
                || !formal->parameters.empty() || formal->primitive
                || formal->type.width || formal->type.element
                || !formal->type.dimensions.empty() || formal->type.isConst) {
                diagnose(
                    statement.source.Start,
                    "invalid gate parameter declaration");
                return false;
            }
            auto &type = formal->type;
            if (type.kind == Kind::Qubit
                && type.direction == ast::Direction::InOut)
                quantum = true;
            else if (
                quantum || type.kind != Kind::Float
                || type.direction != ast::Direction::Input) {
                diagnose(
                    parameter->source.Start,
                    "gate parameters require classical inputs followed by "
                    "qubits");
                return false;
            }
        }
        if (!quantum && !gate.primitive) {
            diagnose(
                statement.source.Start,
                "gate declaration requires quantum parameters");
            return false;
        }
        return gate.primitive || validateGateBody(gate.body, gate.symbol);
    }

    void typeVariableDeclaration(
        ast::Stmt &statement,
        ast::Stmt::Declaration &declaration)
    {
        auto* symbol = declaration.symbol;
        symbol->type = resolveType(declaration.type, statement.source.Start);
        if (!symbol->type) return;
        typeSyntaxExpressions(declaration.type);
        bool constant = declaration.kind == ast::SymbolKind::Constant
                        || declaration.type.isConst;
        if (constant && !declaration.initializer) {
            diagnose(
                statement.source.Start,
                "constant declaration requires an initializer");
            return;
        }
        if (!declaration.initializer) return;
        if (symbol->type->kind == Kind::Qubit) {
            diagnose(
                statement.source.Start,
                "quantum allocation cannot have an initializer");
            return;
        }
        if (!typeExpression(declaration.initializer, symbol->type)) return;
        if (constant && !declaration.initializer->isConstant) {
            diagnose(
                declaration.initializer->source.Start,
                "constant initializer depends on runtime values");
            return;
        }
        convert(
            declaration.initializer,
            *symbol->type,
            constant ? Conversion::ConstantInitializer
                     : Conversion::Assignment);
    }

    void typeCallableDeclaration(
        ast::Stmt &statement,
        ast::Stmt::Declaration &declaration)
    {
        auto* symbol = declaration.symbol;
        ast::Type type;
        type.kind = ast::Type::Kind::Callable;
        for (auto* parameter : declaration.parameters) {
            visitStatement(parameter);
            auto* formal =
                std::get_if<ast::Stmt::Declaration>(&parameter->payload);
            if (!formal || !formal->symbol || !formal->symbol->type) return;
            type.parameters.push_back(formal->symbol->type);
            type.directions.push_back(formal->type.direction);
        }
        type.result =
            resolveType(declaration.type, statement.source.Start, true);
        if (!type.result) return;
        symbol->type = context.addType(std::move(type));
        visitStatement(declaration.body);
    }

    void
    visitDeclaration(ast::Stmt &statement, ast::Stmt::Declaration &declaration)
    {
        auto* symbol = declaration.symbol;
        if (!symbol) return;
        symbol->type = nullptr;
        if (declaration.kind == ast::SymbolKind::Gate
            && !validateGate(statement, declaration))
            return;
        if (declaration.kind == ast::SymbolKind::Alias) {
            diagnose(
                statement.source.Start,
                "alias type inference is not implemented yet");
            return;
        }
        if (declaration.scope)
            typeCallableDeclaration(statement, declaration);
        else
            typeVariableDeclaration(statement, declaration);
    }

    bool isWritable(const ast::Expr &expression) const
    {
        if (expression.category != ast::Expr::ValueCategory::MutableStorage)
            return false;
        if (std::holds_alternative<ast::Expr::Name>(expression.payload))
            return expression.symbol && expression.symbol->isMutable;
        if (auto* index = std::get_if<ast::Expr::Index>(&expression.payload))
            return index->base && isWritable(*index->base);
        return false;
    }

    void visit(ast::Stmt &statement, ast::Stmt::Assignment &assignment)
    {
        if (assignment.compound) {
            diagnose(
                statement.source.Start,
                "compound assignment validation is not implemented yet");
            return;
        }
        if (!assignment.target || !assignment.value) {
            diagnose(
                statement.source.Start,
                "assignment requires a target and a value");
            return;
        }
        if (std::holds_alternative<ast::Expr::Measure>(
                assignment.value->payload)) {
            if (!typeExpression(assignment.value)) return;
            diagnose(
                statement.source.Start,
                "measurement assignment validation is not implemented yet");
            return;
        }
        auto* target = typeExpression(assignment.target);
        if (!target) return;
        if (!isWritable(*assignment.target) || target->kind == Kind::Qubit
            || target->kind == Kind::Callable) {
            diagnose(
                assignment.target->source.Start,
                "assignment target is not writable classical storage");
            return;
        }
        if (!typeExpression(assignment.value, target)) return;
        convert(assignment.value, *target, Conversion::Assignment);
    }

    /// Equal symbol/index pairs identify the same qubit. The index is absent
    /// for scalars and normalized to a nonnegative offset for register
    /// elements.
    using ScalarQubit = std::pair<ast::Symbol*, std::optional<int64_t>>;

    std::optional<ScalarQubit> scalarQubit(ast::Expr &expression)
    {
        if (std::holds_alternative<ast::Expr::Name>(expression.payload)
            && expression.symbol && expression.symbol->declaration)
            return ScalarQubit{expression.symbol, std::nullopt};
        auto* index = std::get_if<ast::Expr::Index>(&expression.payload);
        if (!index || !index->base || index->selectors.size() != 1
            || !index->selectors[0]
            || !std::holds_alternative<ast::Expr::Name>(index->base->payload)
            || !index->base->symbol || !index->base->symbol->declaration
            || !index->base->type || index->base->type->shape.size() != 1
            || !index->base->type->shape[0])
            return std::nullopt;
        auto offset = constantIndex(*index->selectors[0]);
        if (!offset) return std::nullopt;
        if (*offset < 0)
            *offset += static_cast<int64_t>(*index->base->type->shape[0]);
        return ScalarQubit{index->base->symbol, *offset};
    }

    ast::Type* checkGateSignature(ast::Stmt &statement, ast::Stmt::Gate &call)
    {
        if (!call.callee
            || !std::holds_alternative<ast::Expr::Name>(call.callee->payload)
            || !call.callee->symbol
            || call.callee->symbol->kind != ast::SymbolKind::Gate
            || !call.callee->symbol->declaration) {
            diagnose(
                statement.source.Start,
                "gate application requires a declared gate");
            return nullptr;
        }
        auto* signature = typeExpression(call.callee);
        if (!signature) return nullptr;
        if (signature->kind != Kind::Callable || !signature->result
            || signature->result->kind != Kind::Void
            || signature->directions.size() != signature->parameters.size()) {
            diagnose(statement.source.Start, "invalid gate signature");
            return nullptr;
        }
        size_t classical = 0, quantum = 0;
        for (auto* formal : signature->parameters) {
            if (!formal || !formal->shape.empty()
                || (formal->kind != Kind::Float
                    && formal->kind != Kind::Qubit)) {
                diagnose(statement.source.Start, "invalid gate parameter type");
                return nullptr;
            }
            if (formal->kind == Kind::Qubit)
                ++quantum;
            else
                ++classical;
        }
        if (!call.modifiers.empty()) {
            diagnose(
                statement.source.Start,
                "gate modifier validation is not implemented yet");
            return nullptr;
        }
        if (call.parameters.size() != classical
            || call.operands.size() != quantum) {
            diagnose(
                statement.source.Start,
                "gate argument count does not match its signature");
            return nullptr;
        }
        return signature;
    }

    bool checkGateParameters(
        ast::Stmt &statement,
        ast::Stmt::Gate &call,
        const ast::Type &signature)
    {
        size_t parameter = 0;
        for (auto* formal : signature.parameters) {
            if (formal->kind == Kind::Qubit) continue;
            auto*&argument = call.parameters[parameter++];
            if (!argument) {
                diagnose(
                    statement.source.Start,
                    "missing gate parameter expression");
                return false;
            }
            if (!typeExpression(argument)
                || !convert(argument, *formal, Conversion::Promotion))
                return false;
        }
        return true;
    }

    void checkScalarGateOperands(ast::Stmt &statement, ast::Stmt::Gate &call)
    {
        std::vector<ScalarQubit> operands;
        for (auto*&operand : call.operands) {
            if (!operand) {
                diagnose(
                    statement.source.Start,
                    "missing gate operand expression");
                return;
            }
            auto* type = typeExpression(operand);
            if (!type) return;
            if (type->kind != Kind::Qubit
                || operand->category != ast::Expr::ValueCategory::Reference) {
                diagnose(
                    operand->source.Start,
                    "gate operand requires a quantum reference");
                return;
            }
            if (!type->shape.empty()) {
                diagnose(
                    operand->source.Start,
                    "gate broadcasting validation is not implemented yet");
                return;
            }
            auto identity = scalarQubit(*operand);
            if (!identity) {
                diagnose(
                    operand->source.Start,
                    "scalar quantum reference identity is not supported yet");
                return;
            }
            if (llvm::is_contained(operands, *identity)) {
                diagnose(
                    operand->source.Start,
                    "gate operands must refer to distinct qubits");
                return;
            }
            operands.push_back(*identity);
        }
    }

    void visit(ast::Stmt &statement, ast::Stmt::Gate &call)
    {
        auto* signature = checkGateSignature(statement, call);
        if (!signature) return;
        if (!checkGateParameters(statement, call, *signature)) return;
        checkScalarGateOperands(statement, call);
    }

    void visitUnit(ast::CompilationUnit &included)
    {
        llvm::SaveAndRestore guard(unit, &included);
        for (auto* statement : included.statements) visitStatement(statement);
    }

    void visit(ast::Stmt &statement, ast::Stmt::Declaration &node)
    { visitDeclaration(statement, node); }

    void visit(ast::Stmt &statement, ast::Stmt::Include &node)
    {
        if (node.unit) visitUnit(*node.unit);
    }

    template<typename Node>
    void visit(ast::Stmt &, Node &node)
    {
        ast::walkChildren(
            node,
            [&](ast::Expr*&child) {
                if (child) typeExpression(child);
            },
            [&](ast::Stmt*&child) { visitStatement(child); });
    }

    void visitStatement(ast::Stmt* statement)
    {
        if (statement)
            std::visit(
                [&](auto &node) { visit(*statement, node); },
                statement->payload);
    }

public:
    explicit SemanticTypeChecker(ast::ASTContext &context)
            : context(context),
              constantEvaluator(
                  [this](llvm::SMLoc location, const llvm::Twine &message) {
                      diagnose(location, message);
                  },
                  [this](ast::TypeSyntax &type, llvm::SMLoc location) {
                      return resolveType(type, location);
                  })
    {}

    bool run(ast::CompilationUnit &root)
    {
        if (!root.scope) {
            unit = &root;
            diagnose({}, "name binding is required before type checking");
            return false;
        }
        unit = &root;
        // Primitive declarations precede source statements but are not source
        // statements themselves. Calls and lowering reach them through symbols.
        for (auto* symbol : root.scope->declarations) {
            if (symbol->kind != ast::SymbolKind::Gate) continue;
            auto* declaration = symbol->declaration
                                    ? std::get_if<ast::Stmt::Declaration>(
                                          &symbol->declaration->payload)
                                    : nullptr;
            if (!declaration || declaration->kind != ast::SymbolKind::Gate) {
                diagnose({}, "gate has no declaration");
                continue;
            }
            if (declaration->primitive) visitStatement(symbol->declaration);
        }
        visitUnit(root);
        return !hadError;
    }
};

} // namespace

bool checkTypes(ast::ASTContext &context, ast::CompilationUnit &root)
{ return SemanticTypeChecker(context).run(root); }

} // namespace quantum::frontend

#include "qasm/sema/Sema.h"

#include <algorithm>
#include <llvm/ADT/APFloat.h>
#include <llvm/ADT/APSInt.h>
#include <llvm/ADT/STLExtras.h>
#include <llvm/Support/SaveAndRestore.h>

namespace quantum::frontend::detail {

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
    if (lhs.directions != rhs.directions
        || !llvm::equal(
            lhs.parameters,
            rhs.parameters,
            [](auto* lhs, auto* rhs) { return sameType(*lhs, *rhs); }))
        return false;
    return bool(lhs.result) == bool(rhs.result)
           && (!lhs.result || sameType(*lhs.result, *rhs.result));
}

static std::optional<uint64_t> commonWidth(
    std::optional<uint64_t> lhs,
    std::optional<uint64_t> rhs,
    uint64_t defaultWidth)
{
    auto width =
        std::max(lhs.value_or(defaultWidth), rhs.value_or(defaultWidth));
    if ((!lhs || !rhs) && width == defaultWidth) return std::nullopt;
    return width;
}

ast::Type* SemanticTypeChecker::resolveType(
    ast::TypeSyntax &syntax,
    llvm::SMLoc location,
    bool allowVoid)
{
    if (syntax.rank) {
        diagnose(
            location,
            "rank-based array reference types are not supported yet");
        return nullptr;
    }
    ast::Type type;
    type.kind = syntax.kind;
    if (type.kind == Kind::Angle) {
        diagnose(location, "angle types are not supported yet");
        return nullptr;
    }
    bool supported = type.kind == Kind::Void || type.kind == Kind::Qubit
                     || type.kind == Kind::Bit || type.kind == Kind::Bool
                     || type.kind == Kind::Int || type.kind == Kind::UInt
                     || type.kind == Kind::Float || type.kind == Kind::Complex
                     || type.kind == Kind::Array;
    if (!supported || (type.kind == Kind::Void && !allowVoid)) {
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
    if (type.kind == Kind::Array && syntax.dimensions.size() > 7) {
        diagnose(location, "arrays support at most seven dimensions");
        return nullptr;
    }
    for (auto* dimension : syntax.dimensions) {
        if (!dimension) {
            diagnose(location, "missing type dimension expression");
            return nullptr;
        }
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
        if (type.element->kind != Kind::Float || !type.element->shape.empty()) {
            diagnose(location, "complex component type must be a scalar float");
            return nullptr;
        }
    } else if (syntax.element) {
        diagnose(location, "this type does not accept an element type");
        return nullptr;
    }
    return context.addType(std::move(type));
}

ast::Type* SemanticTypeChecker::scalar(Kind kind, std::optional<uint64_t> width)
{ return context.addType(ast::Type{.kind = kind, .width = width}); }

ast::Type* SemanticTypeChecker::commonNumeric(ast::Type &lhs, ast::Type &rhs)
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
            commonWidth(lhs.width, rhs.width, ast::Type::defaultFloatWidth));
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
    auto &result = signedType.getScalarWidth() > unsignedType.getScalarWidth()
                       ? signedType
                       : unsignedType;
    return scalar(result.kind, result.width);
}

ast::TypeSyntax SemanticTypeChecker::syntaxFor(const ast::Type &type)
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

bool SemanticTypeChecker::canConvert(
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
        return type.shape.empty() ? std::optional<uint64_t>(1) : type.shape[0];
    };
    if (source.kind == Kind::Bool && target.kind == Kind::Bit)
        return bitWidth(target) == 1;
    if (integer(source) && target.kind == Kind::Bit)
        return source.width && source.width == bitWidth(target);
    if (source.kind == Kind::Bit && integer(target))
        return target.width && target.width == bitWidth(source);
    return false;
}

bool SemanticTypeChecker::checkConversion(
    ast::Expr* expression,
    ast::Type &target,
    Conversion mode)
{
    auto* source = expression->type;
    if (!source) return false;
    if (mode != Conversion::Explicit
        && std::holds_alternative<ast::Expr::Measure>(expression->payload)) {
        if (target.kind != Kind::Bit) {
            diagnose(
                expression->source.Start,
                "measurement destination must have bit type");
            return false;
        }
        if (source->shape != target.shape) {
            diagnose(
                expression->source.Start,
                "measurement source and destination shapes must match");
            return false;
        }
    }
    bool literalBit = target.kind == Kind::Bit && target.shape.empty()
                      && integer(*source) && expression->isConstant
                      && ConstantEvaluator::canEvaluateInteger(*expression);
    if (literalBit) {
        auto value = constantEvaluator.evaluateInteger(*expression);
        if (!value) return false;
        literalBit = !value->isNegative() && value->getActiveBits() <= 1;
    }
    bool constantIntegerInitializer =
        mode == Conversion::ConstantInitializer && integer(target)
        && integer(*source) && expression->isConstant
        && ConstantEvaluator::canEvaluateInteger(*expression);
    bool constantFloatLiteral =
        mode == Conversion::ConstantInitializer && target.kind == Kind::Float
        && source->kind == Kind::Float
        && constantEvaluator.floatingLiteral(*expression).has_value();
    if (!literalBit && !constantIntegerInitializer && !constantFloatLiteral
        && !canConvert(*source, target, mode)) {
        diagnose(
            expression->source.Start,
            mode == Conversion::Explicit ? "invalid explicit cast"
                                         : "incompatible implicit conversion");
        return false;
    }
    if ((mode == Conversion::Assignment
         || mode == Conversion::ConstantInitializer)
        && integer(target) && expression->isConstant && integer(*source)
        && ConstantEvaluator::canEvaluateInteger(*expression)) {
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
            const auto &semantics =
                target.getScalarWidth() == 16   ? llvm::APFloat::IEEEhalf()
                : target.getScalarWidth() == 32 ? llvm::APFloat::IEEEsingle()
                : target.getScalarWidth() == 64 ? llvm::APFloat::IEEEdouble()
                                                : llvm::APFloat::IEEEquad();
            bool losesInfo;
            auto status = value->convert(
                semantics,
                llvm::APFloat::rmNearestTiesToEven,
                &losesInfo);
            if (!value->isFinite() || (status & llvm::APFloat::opOverflow)) {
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

bool SemanticTypeChecker::convert(
    ast::Expr*&expression,
    ast::Type &target,
    Conversion mode)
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

bool SemanticTypeChecker::checkConstantOperation(
    ast::Expr &expression,
    ast::Type &type)
{
    if (!integer(type) || !expression.isConstant
        || !ConstantEvaluator::canEvaluateInteger(expression))
        return true;
    llvm::SaveAndRestore guard(expression.type, &type);
    auto value = constantEvaluator.evaluateInteger(expression);
    if (!value) return false;
    if (type.kind == Kind::Int
        && !value->isSignedIntN(static_cast<unsigned>(type.getScalarWidth()))) {
        diagnose(
            expression.source.Start,
            "constant integer operation overflows its type");
        return false;
    }
    return true;
}

} // namespace quantum::frontend::detail

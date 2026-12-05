//===---- QASMSemanticAnalysis.cpp - Shared QASM Semantic Analysis ------===//
//
// @author  Lars Schütze (lars.schuetze@tu-dresden.de)
//===----------------------------------------------------------------------===//

#include "QASMSemanticAnalysis.h"

#include "QASMAST.h"

#include <algorithm>
#include <limits>
#include <llvm/ADT/APFloat.h>
#include <llvm/ADT/APInt.h>
#include <llvm/ADT/APSInt.h>
#include <llvm/ADT/DenseMap.h>
#include <llvm/ADT/STLExtras.h>
#include <llvm/ADT/SmallPtrSet.h>
#include <llvm/ADT/Twine.h>
#include <llvm/Support/Error.h>
#include <llvm/Support/SaveAndRestore.h>
#include <type_traits>

namespace quantum::frontend {
namespace {

class SymbolTableBuilder {
    ast::ASTContext &context;
    ast::CompilationUnit* unit = nullptr;
    ast::Scope* scope = nullptr;
    llvm::StringMap<ast::Symbol*> physicalQubits;
    bool hadError = false;

    void diagnose(llvm::SMLoc location, const llvm::Twine &message)
    {
        if (!location.isValid()) {
            const auto* buffer =
                context.sources.getMemoryBuffer(unit->sourceBuffer);
            location = llvm::SMLoc::getFromPointer(buffer->getBufferStart());
        }
        context.sources.PrintMessage(
            location,
            llvm::SourceMgr::DK_Error,
            message);
        hadError = true;
    }

    ast::Scope* makeScope(ast::Scope::Kind kind)
    {
        ast::Scope child;
        child.parent = scope;
        child.parentDeclarationCount = scope ? scope->declarations.size() : 0;
        child.kind = kind;
        return context.addScope(std::move(child));
    }

    void addBuiltin(llvm::StringRef name, ast::SymbolKind kind)
    {
        auto* symbol =
            context.addSymbol(ast::Symbol{.name = name.str(), .kind = kind});
        scope->symbols.try_emplace(name, symbol);
        scope->declarations.push_back(symbol);
    }

    void addBuiltins(ast::Language language)
    {
        addBuiltin("pi", ast::SymbolKind::Constant);
        addBuiltin("U", ast::SymbolKind::Gate);
        if (language == ast::Language::QASM2) {
            addBuiltin("CX", ast::SymbolKind::Gate);
            for (auto name : {"sin", "cos", "tan", "exp", "ln", "sqrt"})
                addBuiltin(name, ast::SymbolKind::Extern);
            return;
        }
        for (auto name : {"π", "tau", "τ", "euler", "ℇ"})
            addBuiltin(name, ast::SymbolKind::Constant);
        addBuiltin("gphase", ast::SymbolKind::Gate);
        for (auto name :
             {"arccos",
              "arcsin",
              "arctan",
              "ceiling",
              "cos",
              "exp",
              "floor",
              "log",
              "mod",
              "popcount",
              "pow",
              "rotl",
              "rotr",
              "sin",
              "sqrt",
              "tan",
              "real",
              "imag",
              "sizeof"})
            addBuiltin(name, ast::SymbolKind::Extern);
    }

    void bindName(ast::Expr &expression, const ast::Expr::Name &name)
    {
        expression.symbol = nullptr;
        // Physical qubits denote hardware locations, not lexical declarations.
        if (unit->language == ast::Language::QASM3
            && llvm::StringRef(name.spelling).starts_with("$")) {
            auto [entry, inserted] =
                physicalQubits.try_emplace(name.spelling, nullptr);
            if (inserted)
                entry->second = context.addSymbol(
                    ast::Symbol{
                        .name = name.spelling,
                        .kind = ast::SymbolKind::Variable});
            expression.symbol = entry->second;
            return;
        }
        expression.symbol = scope->lookup(name.spelling);
        if (!expression.symbol)
            diagnose(
                expression.source.Start,
                "identifier '" + name.spelling
                    + "' is not visible in this scope");
    }

    void visitType(ast::TypeSyntax &type)
    {
        if (type.element) visitType(*type.element);
        visitExpression(type.width);
        for (auto* dimension : type.dimensions) visitExpression(dimension);
    }

    void visitExpression(ast::Expr* expression)
    {
        if (!expression) return;
        expression->type = nullptr;
        expression->category = ast::Expr::ValueCategory::Unresolved;
        expression->isConstant = false;
        std::visit(
            [&](auto &node) {
                using T = std::decay_t<decltype(node)>;
                if constexpr (std::is_same_v<T, ast::Expr::Name>) {
                    bindName(*expression, node);
                } else if constexpr (std::is_same_v<T, ast::Expr::Operation>) {
                    for (auto* operand : node.operands)
                        visitExpression(operand);
                } else if constexpr (std::is_same_v<T, ast::Expr::Call>) {
                    visitExpression(node.callee);
                    for (auto* argument : node.arguments)
                        visitExpression(argument);
                    for (auto* operand : node.operands)
                        visitExpression(operand);
                } else if constexpr (std::is_same_v<T, ast::Expr::Cast>) {
                    visitType(node.type);
                    visitExpression(node.operand);
                } else if constexpr (std::is_same_v<T, ast::Expr::Measure>) {
                    visitExpression(node.operand);
                } else if constexpr (std::is_same_v<T, ast::Expr::Index>) {
                    visitExpression(node.base);
                    for (auto* selector : node.selectors)
                        visitExpression(selector);
                } else if constexpr (std::is_same_v<T, ast::Expr::Range>) {
                    visitExpression(node.start);
                    visitExpression(node.step);
                    visitExpression(node.stop);
                } else if constexpr (std::is_same_v<T, ast::Expr::Aggregate>) {
                    for (auto* element : node.elements)
                        visitExpression(element);
                }
            },
            expression->payload);
    }

    ast::Symbol*
    declare(ast::Stmt &statement, ast::Stmt::Declaration &declaration)
    {
        if (auto* previous = scope->lookupLocal(declaration.name)) {
            diagnose(
                statement.source.Start,
                "redeclaration of '" + declaration.name + "'");
            if (previous->declaration
                && previous->declaration->source.Start.isValid())
                context.sources.PrintMessage(
                    previous->declaration->source.Start,
                    llvm::SourceMgr::DK_Note,
                    "previous declaration is here");
            return nullptr;
        }
        auto* symbol = context.addSymbol(
            ast::Symbol{
                .name = declaration.name,
                .kind = declaration.kind,
                .declaration = &statement,
                .isMutable =
                    declaration.kind == ast::SymbolKind::Variable
                    && !declaration.type.isConst
                    && declaration.type.direction != ast::Direction::Input,
                .direction = declaration.type.direction});
        scope->symbols.try_emplace(symbol->name, symbol);
        scope->declarations.push_back(symbol);
        declaration.symbol = symbol;
        return symbol;
    }

    void
    visitDeclaration(ast::Stmt &statement, ast::Stmt::Declaration &declaration)
    {
        declaration.symbol = nullptr;
        declaration.scope = nullptr;
        bool callable = declaration.kind == ast::SymbolKind::Gate
                        || declaration.kind == ast::SymbolKind::Opaque
                        || declaration.kind == ast::SymbolKind::Subroutine
                        || declaration.kind == ast::SymbolKind::Extern;
        if (!callable) {
            // A declaration is not visible within its own type or initializer.
            visitType(declaration.type);
            visitExpression(declaration.initializer);
            declare(statement, declaration);
            return;
        }
        if (!declare(statement, declaration)) return;
        auto kind = declaration.kind == ast::SymbolKind::Gate
                            || declaration.kind == ast::SymbolKind::Opaque
                        ? ast::Scope::Kind::Gate
                        : ast::Scope::Kind::Subroutine;
        declaration.scope = makeScope(kind);
        llvm::SaveAndRestore guard(scope, declaration.scope);
        for (auto* parameter : declaration.parameters)
            visitStatement(parameter);
        visitType(declaration.type);
        visitExpression(declaration.initializer);
        if (!declaration.body) return;
        // Parameters and the outermost body block share the callable scope.
        if (auto* body =
                std::get_if<ast::Stmt::Block>(&declaration.body->payload)) {
            body->scope = scope;
            for (auto* child : body->statements) visitStatement(child);
        } else {
            visitStatement(declaration.body);
        }
    }

    void visitScopedStatement(ast::Stmt* statement)
    {
        if (!statement) return;
        if (std::holds_alternative<ast::Stmt::Block>(statement->payload)) {
            visitStatement(statement);
            return;
        }
        llvm::SaveAndRestore guard(scope, makeScope(ast::Scope::Kind::Block));
        visitStatement(statement);
    }

    void visitControl(ast::Stmt::Control &control)
    {
        visitExpression(control.condition);
        visitExpression(control.iterable);
        control.scope = nullptr;
        if (control.kind == ast::Stmt::Control::Kind::For) {
            control.scope = makeScope(ast::Scope::Kind::Block);
            llvm::SaveAndRestore guard(scope, control.scope);
            visitStatement(control.variable);
            visitScopedStatement(control.body);
            return;
        }
        visitScopedStatement(control.body);
        visitScopedStatement(control.elseBody);
        for (auto &arm : control.cases) {
            for (auto* label : arm.labels) visitExpression(label);
            visitScopedStatement(arm.body);
        }
    }

    void visitUnit(ast::CompilationUnit &included)
    {
        llvm::SaveAndRestore guard(unit, &included);
        included.scope = scope;
        for (auto* statement : included.statements) visitStatement(statement);
    }

    void visitStatement(ast::Stmt* statement)
    {
        if (!statement) return;
        std::visit(
            [&](auto &node) {
                using T = std::decay_t<decltype(node)>;
                if constexpr (std::is_same_v<T, ast::Stmt::Declaration>) {
                    visitDeclaration(*statement, node);
                } else if constexpr (std::is_same_v<T, ast::Stmt::Block>) {
                    node.scope = makeScope(ast::Scope::Kind::Block);
                    llvm::SaveAndRestore guard(scope, node.scope);
                    for (auto* child : node.statements) visitStatement(child);
                } else if constexpr (std::is_same_v<T, ast::Stmt::Assignment>) {
                    visitExpression(node.target);
                    visitExpression(node.value);
                } else if constexpr (std::is_same_v<T, ast::Stmt::Gate>) {
                    visitExpression(node.callee);
                    for (auto* parameter : node.parameters)
                        visitExpression(parameter);
                    for (auto* operand : node.operands)
                        visitExpression(operand);
                    for (auto &modifier : node.modifiers)
                        visitExpression(modifier.argument);
                } else if constexpr (std::is_same_v<T, ast::Stmt::Action>) {
                    for (auto* operand : node.operands)
                        visitExpression(operand);
                } else if constexpr (std::is_same_v<T, ast::Stmt::Control>) {
                    visitControl(node);
                } else if constexpr (std::is_same_v<T, ast::Stmt::Exit>) {
                    visitExpression(node.value);
                } else if constexpr (std::is_same_v<T, ast::Stmt::Include>) {
                    if (node.unit)
                        visitUnit(*node.unit);
                    else
                        diagnose(
                            statement->source.Start,
                            "include has no resolved compilation unit");
                }
            },
            statement->payload);
    }

public:
    explicit SymbolTableBuilder(ast::ASTContext &context) : context(context) {}

    bool run(ast::CompilationUnit &root)
    {
        scope = makeScope(ast::Scope::Kind::Global);
        addBuiltins(root.language);
        visitUnit(root);
        return !hadError;
    }
};

class SemanticTypeChecker {
    ast::ASTContext &context;
    ast::CompilationUnit* unit = nullptr;
    llvm::DenseMap<ast::Symbol*, llvm::APInt> constants;
    llvm::SmallPtrSet<ast::Symbol*, 8> evaluating;
    bool hadError = false;
    bool sizeExpression = false;
    unsigned errorCount = 0;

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

    static llvm::APInt normalize(llvm::APInt value)
    { return value.sextOrTrunc(std::max(2u, value.getSignificantBits())); }

    std::optional<unsigned> bitWidth(uint64_t width, llvm::SMLoc location)
    {
        if (width > std::numeric_limits<unsigned>::max()) {
            diagnose(location, "integer constant is too large to evaluate");
            return std::nullopt;
        }
        return static_cast<unsigned>(width);
    }

    std::optional<llvm::APInt> multiply(
        const llvm::APInt &lhs,
        const llvm::APInt &rhs,
        llvm::SMLoc location)
    {
        auto width =
            bitWidth(uint64_t(lhs.getBitWidth()) + rhs.getBitWidth(), location);
        if (!width) return std::nullopt;
        return normalize(lhs.sext(*width) * rhs.sext(*width));
    }

    std::optional<llvm::APInt> evaluateOperation(
        ast::Expr::Operator op,
        const std::vector<ast::Expr*> &operands,
        llvm::SMLoc location)
    {
        using Op = ast::Expr::Operator;
        if (operands.empty() || operands.size() > 2) {
            diagnose(location, "invalid integer constant operation");
            return std::nullopt;
        }
        auto lhs = evaluateInteger(*operands[0]);
        if (!lhs) return std::nullopt;
        if (operands.size() == 1) {
            if (op == Op::Plus) return lhs;
            if (op == Op::Minus) {
                auto width =
                    bitWidth(uint64_t(lhs->getBitWidth()) + 1, location);
                if (!width) return std::nullopt;
                return normalize(-lhs->sext(*width));
            }
            diagnose(
                location,
                "unsupported unary operator in integer size expression");
            return std::nullopt;
        }
        auto rhs = evaluateInteger(*operands[1]);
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
                diagnose(
                    location,
                    "division by zero in integer size expression");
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
                diagnose(
                    location,
                    "invalid exponent in integer size expression");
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

    std::optional<llvm::APInt> evaluateInteger(ast::Expr &expression)
    {
        auto location = expression.source.Start;
        if (auto* literal =
                std::get_if<ast::Expr::Literal>(&expression.payload)) {
            if (literal->kind != ast::Expr::LiteralKind::Integer) {
                diagnose(
                    location,
                    "size expression must have an integer value");
                return std::nullopt;
            }
            std::string spelling;
            for (char c : literal->spelling)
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
            auto width =
                bitWidth(uint64_t(value.getActiveBits()) + 1, location);
            if (!width) return std::nullopt;
            return normalize(value.zextOrTrunc(std::max(2u, *width)));
        }
        if (auto* operation =
                std::get_if<ast::Expr::Operation>(&expression.payload)) {
            auto value =
                evaluateOperation(operation->op, operation->operands, location);
            if (value && expression.type
                && expression.type->kind == ast::Type::Kind::UInt) {
                auto bits = value->sextOrTrunc(
                    static_cast<unsigned>(expression.type->getScalarWidth()));
                return normalize(bits.zext(bits.getBitWidth() + 1));
            }
            return value;
        }
        if (auto* cast = std::get_if<ast::Expr::Cast>(&expression.payload)) {
            auto* type = resolveType(cast->type, location);
            if (!type) return std::nullopt;
            if (type->kind != ast::Type::Kind::Int
                && type->kind != ast::Type::Kind::UInt) {
                diagnose(
                    location,
                    "size expression must have an integer value");
                return std::nullopt;
            }
            auto value = evaluateInteger(*cast->operand);
            if (!value) return std::nullopt;
            auto bits = value->sextOrTrunc(
                static_cast<unsigned>(type->getScalarWidth()));
            if (type->kind == ast::Type::Kind::UInt)
                bits = bits.zext(bits.getBitWidth() + 1);
            return normalize(std::move(bits));
        }
        if (std::holds_alternative<ast::Expr::Name>(expression.payload)) {
            auto* symbol = expression.symbol;
            if (!symbol) return std::nullopt;
            if (auto entry = constants.find(symbol); entry != constants.end())
                return entry->second;
            auto* declaration = symbol->declaration
                                    ? std::get_if<ast::Stmt::Declaration>(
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
                    && (unsignedType
                            ? value->getActiveBits() > *type->width
                            : !value->isSignedIntN(
                                  static_cast<unsigned>(*type->width))))) {
                diagnose(
                    location,
                    "integer constant does not fit its declared type");
                return std::nullopt;
            }
            constants.try_emplace(symbol, *value);
            return value;
        }
        if (auto* call = std::get_if<ast::Expr::Call>(&expression.payload)) {
            auto* callee = call->callee ? call->callee->symbol : nullptr;
            if (callee && !callee->declaration && call->operands.empty()) {
                if ((callee->name == "pow" || callee->name == "mod")
                    && call->arguments.size() == 2)
                    return evaluateOperation(
                        callee->name == "pow" ? ast::Expr::Operator::Power
                                              : ast::Expr::Operator::Remainder,
                        call->arguments,
                        location);
                if (callee->name == "sizeof" && !call->arguments.empty()
                    && call->arguments.size() <= 2) {
                    auto* source = call->arguments[0]->symbol;
                    auto* type = source ? source->type : nullptr;
                    llvm::APInt dimension(2, 0);
                    if (call->arguments.size() == 2) {
                        auto value = evaluateInteger(*call->arguments[1]);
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
                        diagnose(
                            location,
                            "sizeof requires a statically known extent");
                        return std::nullopt;
                    }
                    return llvm::APInt(65, *extent);
                }
            }
        }
        diagnose(location, "unsupported compile-time integer size expression");
        return std::nullopt;
    }

    std::optional<uint64_t> evaluateSize(ast::Expr &expression)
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

    ast::Type* resolveType(
        ast::TypeSyntax &syntax,
        llvm::SMLoc location,
        bool allowVoid = false)
    {
        using Kind = ast::Type::Kind;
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
            auto width = evaluateSize(*syntax.width);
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
            auto size = evaluateSize(*dimension);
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

    using Kind = ast::Type::Kind;
    enum class Conversion {
        Explicit,
        Implicit,
        Assignment,
        Promotion,
        ConstantInitializer
    };

    static bool integer(const ast::Type &type)
    {
        return type.shape.empty()
               && (type.kind == Kind::Int || type.kind == Kind::UInt);
    }

    static bool numeric(const ast::Type &type)
    {
        return type.shape.empty()
               && (integer(type) || type.kind == Kind::Float
                   || type.kind == Kind::Complex || type.kind == Kind::Bool);
    }

    static bool boolean(const ast::Type &type)
    {
        return type.shape.empty()
               && (type.kind == Kind::Bool || type.kind == Kind::Bit);
    }

    static bool sameType(const ast::Type &lhs, const ast::Type &rhs)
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

    ast::Type* scalar(Kind kind, std::optional<uint64_t> width = {})
    { return context.addType(ast::Type{.kind = kind, .width = width}); }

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

    static bool integerEvaluable(const ast::Expr &expression)
    {
        if (auto* literal =
                std::get_if<ast::Expr::Literal>(&expression.payload))
            return literal->kind == ast::Expr::LiteralKind::Integer;
        if (auto* operation =
                std::get_if<ast::Expr::Operation>(&expression.payload)) {
            using Op = ast::Expr::Operator;
            switch (operation->op) {
            case Op::Plus:
            case Op::Minus:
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
            return llvm::all_of(operation->operands, [](auto* child) {
                return integerEvaluable(*child);
            });
        }
        if (auto* cast = std::get_if<ast::Expr::Cast>(&expression.payload))
            return (cast->type.kind == Kind::Int
                    || cast->type.kind == Kind::UInt)
                   && integerEvaluable(*cast->operand);
        if (auto* call = std::get_if<ast::Expr::Call>(&expression.payload)) {
            auto* callee = call->callee ? call->callee->symbol : nullptr;
            if (!callee || callee->declaration || !expression.isConstant)
                return false;
            if (callee->name == "sizeof") return true;
            return (callee->name == "mod" || callee->name == "pow")
                   && llvm::all_of(call->arguments, [](auto* arg) {
                          return integerEvaluable(*arg);
                      });
        }
        if (expression.symbol && expression.symbol->declaration) {
            auto* declaration = std::get_if<ast::Stmt::Declaration>(
                &expression.symbol->declaration->payload);
            return declaration && declaration->initializer
                   && expression.isConstant
                   && integerEvaluable(*declaration->initializer);
        }
        return false;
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

    std::optional<llvm::APFloat> floatingLiteral(ast::Expr &expression)
    {
        if (auto* operation =
                std::get_if<ast::Expr::Operation>(&expression.payload)) {
            if (operation->operands.size() != 1
                || operation->op != ast::Expr::Operator::Minus)
                return std::nullopt;
            auto value = floatingLiteral(*operation->operands[0]);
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
        auto parsed = value.convertFromString(
            spelling,
            llvm::APFloat::rmNearestTiesToEven);
        if (!parsed) {
            llvm::consumeError(parsed.takeError());
            diagnose(expression.source.Start, "invalid floating-point literal");
            return std::nullopt;
        }
        return value;
    }

    bool
    checkConversion(ast::Expr* expression, ast::Type &target, Conversion mode)
    {
        auto* source = expression->type;
        if (!source) return false;
        bool literalBit = target.kind == Kind::Bit && target.shape.empty()
                          && integer(*source) && expression->isConstant
                          && integerEvaluable(*expression);
        if (literalBit) {
            auto value = evaluateInteger(*expression);
            if (!value) return false;
            literalBit = !value->isNegative() && value->getActiveBits() <= 1;
        }
        bool constantIntegerInitializer =
            mode == Conversion::ConstantInitializer && integer(target)
            && integer(*source) && expression->isConstant
            && integerEvaluable(*expression);
        bool constantFloatLiteral = mode == Conversion::ConstantInitializer
                                    && target.kind == Kind::Float
                                    && source->kind == Kind::Float
                                    && floatingLiteral(*expression).has_value();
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
            && integerEvaluable(*expression)) {
            auto value = evaluateInteger(*expression);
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
            auto value = floatingLiteral(*expression);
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
            || !integerEvaluable(expression))
            return true;
        llvm::SaveAndRestore guard(expression.type, &type);
        auto value = evaluateInteger(expression);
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

    ast::Type*
    typeOperation(ast::Expr &expression, ast::Expr::Operation &operation)
    {
        using Op = ast::Expr::Operator;
        if (operation.operands.empty() || operation.operands.size() > 2) {
            diagnose(expression.source.Start, "invalid expression arity");
            return nullptr;
        }
        for (auto*&operand : operation.operands)
            if (!typeExpression(operand)) return nullptr;
        expression.isConstant = llvm::all_of(
            operation.operands,
            [](auto* operand) { return operand->isConstant; });
        auto* lhs = operation.operands[0]->type;
        if (operation.operands.size() == 1) {
            if (operation.op == Op::LogicalNot && boolean(*lhs)) {
                auto* result = scalar(Kind::Bool);
                if (!convert(
                        operation.operands[0],
                        *result,
                        Conversion::Promotion))
                    return nullptr;
                return result;
            }
            if ((operation.op == Op::Plus || operation.op == Op::Minus)
                && numeric(*lhs) && lhs->kind != Kind::Bool) {
                if (!checkConstantOperation(expression, *lhs)) return nullptr;
                return lhs;
            }
            if (operation.op == Op::BitNot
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
        auto* rhs = operation.operands[1]->type;
        bool logical =
            operation.op == Op::LogicalAnd || operation.op == Op::LogicalOr;
        bool equality =
            operation.op == Op::Equal || operation.op == Op::NotEqual;
        bool comparison = equality || operation.op == Op::Less
                          || operation.op == Op::LessEqual
                          || operation.op == Op::Greater
                          || operation.op == Op::GreaterEqual;
        bool bitwise = operation.op == Op::BitAnd || operation.op == Op::BitOr
                       || operation.op == Op::BitXor;
        if (logical) {
            if (!boolean(*lhs) || !boolean(*rhs)) {
                diagnose(
                    expression.source.Start,
                    "logical operators require scalar Boolean operands");
                return nullptr;
            }
            auto* result = scalar(Kind::Bool);
            if (!convert(operation.operands[0], *result, Conversion::Promotion)
                || !convert(
                    operation.operands[1],
                    *result,
                    Conversion::Promotion))
                return nullptr;
            return result;
        }
        if (operation.op == Op::ShiftLeft || operation.op == Op::ShiftRight) {
            if ((!integer(*lhs) && lhs->kind != Kind::Bit) || !integer(*rhs)) {
                diagnose(
                    expression.source.Start,
                    "invalid shift operand types");
                return nullptr;
            }
            if (integer(*lhs) && !lhs->width
                && !operation.operands[0]->isConstant) {
                diagnose(
                    expression.source.Start,
                    "bit shifts require an explicit integer width");
                return nullptr;
            }
            if (operation.operands[1]->isConstant
                && integerEvaluable(*operation.operands[1])) {
                auto amount = evaluateInteger(*operation.operands[1]);
                if (!amount) return nullptr;
                if (amount->isNegative()) {
                    diagnose(expression.source.Start, "negative shift count");
                    return nullptr;
                }
            }
            if (!checkConstantOperation(expression, *lhs)) return nullptr;
            return lhs;
        }
        if (equality && boolean(*lhs) && boolean(*rhs)) {
            auto* result = scalar(Kind::Bool);
            if (!convert(operation.operands[0], *result, Conversion::Promotion)
                || !convert(
                    operation.operands[1],
                    *result,
                    Conversion::Promotion))
                return nullptr;
            return result;
        }
        if (lhs->kind == Kind::Bit || rhs->kind == Kind::Bit) {
            if (lhs->kind == Kind::Bit && sameType(*lhs, *rhs)
                && (bitwise || comparison))
                return comparison ? scalar(Kind::Bool) : lhs;
            diagnose(
                expression.source.Start,
                "incompatible bit-register operands");
            return nullptr;
        }
        auto* common = commonNumeric(*lhs, *rhs);
        if (!common
            || (!equality && comparison && common->kind == Kind::Complex)
            || ((bitwise || operation.op == Op::Remainder)
                && !integer(*common))) {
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
        if (!convert(operation.operands[0], *common, Conversion::Promotion)
            || !convert(operation.operands[1], *common, Conversion::Promotion))
            return nullptr;
        if ((operation.op == Op::Divide || operation.op == Op::Remainder)
            && integer(*rhs) && operation.operands[1]->isConstant
            && integerEvaluable(*operation.operands[1])) {
            auto divisor = evaluateInteger(*operation.operands[1]);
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
        auto arity = [&](size_t count) {
            if (call.arguments.size() == count) return true;
            diagnose(
                expression.source.Start,
                "wrong number of built-in function arguments");
            return false;
        };
        expression.isConstant = llvm::all_of(call.arguments, [](auto* arg) {
            return arg->isConstant;
        });
        if (name == "sizeof") {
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
            if (expression.isConstant && !evaluateInteger(expression))
                return nullptr;
            return scalar(Kind::UInt);
        }
        if (name == "real" || name == "imag") {
            if (!arity(1)) return nullptr;
            if (call.arguments[0]->type->kind != Kind::Complex) {
                diagnose(
                    expression.source.Start,
                    "real and imag require a complex argument");
                return nullptr;
            }
            return call.arguments[0]->type->element;
        }
        if (name == "popcount" || name == "rotl" || name == "rotr") {
            if (!arity(name == "popcount" ? 1 : 2)) return nullptr;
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
        if (name == "mod" || name == "pow") {
            if (!arity(2)) return nullptr;
            auto* result = commonNumeric(
                *call.arguments[0]->type,
                *call.arguments[1]->type);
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
        if (!arity(1)) return nullptr;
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
        if (!integerEvaluable(expression)) {
            diagnose(
                expression.source.Start,
                "constant index expression is not supported yet");
            return std::nullopt;
        }
        auto value = evaluateInteger(expression);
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
            && expected->kind == Kind::Array) {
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
        for (auto*&child : aggregate.elements)
            if (!typeExpression(child)) return nullptr;
        expression.isConstant = llvm::all_of(
            aggregate.elements,
            [](auto* child) { return child->isConstant; });
        auto* element = aggregate.elements[0]->type;
        if (aggregate.kind == Aggregate::Kind::Concat) {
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
                expression.category =
                    mutableStorage ? ast::Expr::ValueCategory::MutableStorage
                                   : ast::Expr::ValueCategory::Reference;
            return context.addType(std::move(result));
        }
        for (auto* child : aggregate.elements) {
            if (aggregate.kind == Aggregate::Kind::Set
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

    ast::Type*
    typeExpression(ast::Expr*&expression, ast::Type* expected = nullptr)
    {
        if (!expression) return nullptr;
        if (expression->type
            && expression->category != ast::Expr::ValueCategory::Unresolved)
            return expression->type;
        expression->category = ast::Expr::ValueCategory::Value;
        expression->isConstant = false;
        auto* result = std::visit(
            [&](auto &node) -> ast::Type* {
                using T = std::decay_t<decltype(node)>;
                if constexpr (std::is_same_v<T, ast::Expr::Literal>) {
                    expression->isConstant = true;
                    switch (node.kind) {
                    case ast::Expr::LiteralKind::Integer:
                    {
                        // QASM2 parameter arithmetic is real-valued;
                        // designators remain integers.
                        if (unit->language == ast::Language::QASM2
                            && !sizeExpression)
                            return scalar(
                                Kind::Float,
                                ast::Type::defaultFloatWidth);
                        auto value = evaluateInteger(*expression);
                        if (!value) return nullptr;
                        auto bits = std::max<uint64_t>(
                            ast::Type::defaultIntegerWidth,
                            value->getSignificantBits());
                        if (bits > (1u << 24) - 1) {
                            diagnose(
                                expression->source.Start,
                                "integer literal width is not supported by "
                                "MLIR");
                            return nullptr;
                        }
                        return scalar(Kind::Int, bits);
                    }
                    case ast::Expr::LiteralKind::Real:
                        return scalar(Kind::Float, 64);
                    case ast::Expr::LiteralKind::Boolean:
                        return scalar(Kind::Bool);
                    case ast::Expr::LiteralKind::Imaginary:
                    {
                        auto number =
                            llvm::StringRef(node.spelling).drop_back(2).trim();
                        auto width =
                            number.find_first_of(".eE") != llvm::StringRef::npos
                                ? std::optional<uint64_t>(64)
                                : std::nullopt;
                        return context.addType(
                            ast::Type{
                                .kind = Kind::Complex,
                                .element = scalar(Kind::Float, width)});
                    }
                    case ast::Expr::LiteralKind::BitString:
                    {
                        uint64_t count = llvm::count_if(
                            node.spelling,
                            [](char c) { return c == '0' || c == '1'; });
                        return context.addType(
                            ast::Type{.kind = Kind::Bit, .shape = {count}});
                    }
                    }
                } else if constexpr (std::is_same_v<T, ast::Expr::Name>) {
                    auto* symbol = expression->symbol;
                    if (!symbol) return nullptr;
                    if (!symbol->type && !symbol->declaration) {
                        symbol->type =
                            symbol->kind == ast::SymbolKind::Constant
                                ? scalar(Kind::Float, 64)
                            : symbol->kind == ast::SymbolKind::Variable
                                ? scalar(Kind::Qubit)
                                : scalar(Kind::Callable);
                    }
                    if (!symbol->type) {
                        diagnose(
                            expression->source.Start,
                            "identifier has no resolved type");
                        return nullptr;
                    }
                    expression->isConstant =
                        symbol->kind == ast::SymbolKind::Constant;
                    if (auto* declaration =
                            symbol->declaration
                                ? std::get_if<ast::Stmt::Declaration>(
                                      &symbol->declaration->payload)
                                : nullptr)
                        expression->isConstant |= declaration->type.isConst;
                    expression->category =
                        symbol->type->kind == Kind::Qubit
                            ? ast::Expr::ValueCategory::Reference
                        : symbol->isMutable
                            ? ast::Expr::ValueCategory::MutableStorage
                        : expression->isConstant
                                || symbol->type->kind == Kind::Callable
                            ? ast::Expr::ValueCategory::Value
                            : ast::Expr::ValueCategory::Reference;
                    return symbol->type;
                } else if constexpr (std::is_same_v<T, ast::Expr::Operation>) {
                    return typeOperation(*expression, node);
                } else if constexpr (std::is_same_v<T, ast::Expr::Call>) {
                    return typeCall(*expression, node);
                } else if constexpr (std::is_same_v<T, ast::Expr::Cast>) {
                    auto* target =
                        resolveType(node.type, expression->source.Start);
                    auto* source = typeExpression(node.operand);
                    if (!target || !source) return nullptr;
                    typeSyntaxExpressions(node.type);
                    if (!checkConversion(
                            node.operand,
                            *target,
                            node.isImplicit ? Conversion::Implicit
                                            : Conversion::Explicit))
                        return nullptr;
                    expression->isConstant = node.operand->isConstant;
                    return target;
                } else if constexpr (std::is_same_v<T, ast::Expr::Measure>) {
                    auto* operand = typeExpression(node.operand);
                    if (!operand) return nullptr;
                    if (operand->kind != Kind::Qubit) {
                        diagnose(
                            expression->source.Start,
                            "measurement requires quantum operands");
                        return nullptr;
                    }
                    return context.addType(
                        ast::Type{.kind = Kind::Bit, .shape = operand->shape});
                } else if constexpr (std::is_same_v<T, ast::Expr::Index>) {
                    return typeIndex(*expression, node);
                } else if constexpr (std::is_same_v<T, ast::Expr::Range>) {
                    expression->isConstant = true;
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
                        expression->isConstant &= (*bound)->isConstant;
                    }
                    return context.addType(
                        ast::Type{
                            .kind = Kind::Array,
                            .element = scalar(Kind::Int),
                            .shape = {std::nullopt}});
                } else if constexpr (std::is_same_v<T, ast::Expr::Aggregate>) {
                    return typeAggregate(*expression, node, expected);
                }
                return nullptr;
            },
            expression->payload);
        expression->type = result;
        return result;
    }

    void typeSyntaxExpressions(ast::TypeSyntax &syntax)
    {
        llvm::SaveAndRestore guard(sizeExpression, true);
        if (syntax.element) typeSyntaxExpressions(*syntax.element);
        if (syntax.width) typeExpression(syntax.width);
        for (auto*&dimension : syntax.dimensions) typeExpression(dimension);
    }

    void
    visitDeclaration(ast::Stmt &statement, ast::Stmt::Declaration &declaration)
    {
        auto* symbol = declaration.symbol;
        if (!symbol) return;
        symbol->type = nullptr;
        if (declaration.kind == ast::SymbolKind::Alias) {
            diagnose(
                statement.source.Start,
                "alias type inference is not implemented yet");
            return;
        }
        bool callable = declaration.scope != nullptr;
        if (!callable) {
            symbol->type =
                resolveType(declaration.type, statement.source.Start);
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
            if (declaration.initializer) {
                if (symbol->type->kind == Kind::Qubit) {
                    diagnose(
                        statement.source.Start,
                        "quantum allocation cannot have an initializer");
                    return;
                }
                if (!typeExpression(declaration.initializer, symbol->type))
                    return;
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
            return;
        }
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

    void visitUnit(ast::CompilationUnit &included)
    {
        llvm::SaveAndRestore guard(unit, &included);
        for (auto* statement : included.statements) visitStatement(statement);
    }

    void visitStatement(ast::Stmt* statement)
    {
        if (!statement) return;
        std::visit(
            [&](auto &node) {
                using T = std::decay_t<decltype(node)>;
                if constexpr (std::is_same_v<T, ast::Stmt::Declaration>) {
                    visitDeclaration(*statement, node);
                } else if constexpr (std::is_same_v<T, ast::Stmt::Block>) {
                    for (auto* child : node.statements) visitStatement(child);
                } else if constexpr (std::is_same_v<T, ast::Stmt::Assignment>) {
                    typeExpression(node.target);
                    typeExpression(node.value);
                } else if constexpr (std::is_same_v<T, ast::Stmt::Action>) {
                    for (auto*&operand : node.operands) typeExpression(operand);
                } else if constexpr (std::is_same_v<T, ast::Stmt::Gate>) {
                    typeExpression(node.callee);
                    for (auto*&parameter : node.parameters)
                        typeExpression(parameter);
                    for (auto*&operand : node.operands) typeExpression(operand);
                    for (auto &modifier : node.modifiers)
                        if (modifier.argument)
                            typeExpression(modifier.argument);
                } else if constexpr (std::is_same_v<T, ast::Stmt::Exit>) {
                    if (node.value) typeExpression(node.value);
                } else if constexpr (std::is_same_v<T, ast::Stmt::Control>) {
                    if (node.condition) typeExpression(node.condition);
                    if (node.iterable) typeExpression(node.iterable);
                    for (auto &arm : node.cases)
                        for (auto*&label : arm.labels) typeExpression(label);
                    visitStatement(node.variable);
                    visitStatement(node.body);
                    visitStatement(node.elseBody);
                    for (auto &arm : node.cases) visitStatement(arm.body);
                } else if constexpr (std::is_same_v<T, ast::Stmt::Include>) {
                    if (node.unit) visitUnit(*node.unit);
                }
            },
            statement->payload);
    }

public:
    explicit SemanticTypeChecker(ast::ASTContext &context) : context(context) {}

    bool run(ast::CompilationUnit &root)
    {
        visitUnit(root);
        return !hadError;
    }
};

} // namespace

bool analyzeSemantics(ast::ASTContext &context, ast::CompilationUnit &root)
{
    if (!SymbolTableBuilder(context).run(root)) return false;
    return SemanticTypeChecker(context).run(root);
}

} // namespace quantum::frontend

//===---- QASMSemanticAnalysis.cpp - Shared QASM Semantic Analysis ------===//
//
// @author  Lars Schütze (lars.schuetze@tu-dresden.de)
//===----------------------------------------------------------------------===//

#include "QASMSemanticAnalysis.h"

#include "QASMAST.h"

#include <algorithm>
#include <limits>
#include <llvm/ADT/APInt.h>
#include <llvm/ADT/DenseMap.h>
#include <llvm/ADT/SmallPtrSet.h>
#include <llvm/ADT/Twine.h>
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

class DeclarationTypeResolver {
    ast::ASTContext &context;
    ast::CompilationUnit* unit = nullptr;
    llvm::DenseMap<ast::Symbol*, llvm::APInt> constants;
    llvm::SmallPtrSet<ast::Symbol*, 8> evaluating;
    bool hadError = false;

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
                std::get_if<ast::Expr::Operation>(&expression.payload))
            return evaluateOperation(
                operation->op,
                operation->operands,
                location);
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
            if (!type->width) {
                if (type->kind == ast::Type::Kind::UInt
                    && value->isNegative()) {
                    diagnose(
                        location,
                        "negative constant cast requires an explicit unsigned "
                        "width");
                    return std::nullopt;
                }
                return value;
            }
            auto bits = value->sextOrTrunc(static_cast<unsigned>(*type->width));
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
                } else if constexpr (std::is_same_v<T, ast::Stmt::Control>) {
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
    explicit DeclarationTypeResolver(ast::ASTContext &context)
            : context(context)
    {}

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
    return DeclarationTypeResolver(context).run(root);
}

} // namespace quantum::frontend

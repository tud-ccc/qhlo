//===---- QASMSemanticAnalysis.cpp - Shared QASM Semantic Analysis ------===//
//
// @author  Lars Schütze (lars.schuetze@tu-dresden.de)
//===----------------------------------------------------------------------===//

#include "QASMSemanticAnalysis.h"

#include "QASMAST.h"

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

} // namespace

bool analyzeSemantics(ast::ASTContext &context, ast::CompilationUnit &root)
{ return SymbolTableBuilder(context).run(root); }

} // namespace quantum::frontend

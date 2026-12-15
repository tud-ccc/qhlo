//===---- NameBinding.cpp - Shared QASM Semantic Analysis
//--------------===//
//
// @author  Lars Schütze (lars.schuetze@tu-dresden.de)
//===----------------------------------------------------------------------===//

#include "qasm/sema/NameBinding.h"

#include "qasm/ast/AST.h"
#include "qasm/ast/ASTWalk.h"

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

    void addPrimitiveGate(
        llvm::StringRef name,
        ast::Stmt::CallableDeclaration::Primitive primitive,
        unsigned classical,
        unsigned quantum)
    {
        ast::Stmt::CallableDeclaration gate{
            .kind = ast::SymbolKind::Gate,
            .name = name.str(),
            .type = {},
            .primitive = primitive};
        auto addParameter = [&](ast::Type::Kind kind,
                                ast::Direction direction,
                                std::string name) {
            ast::Stmt::VariableDeclaration parameter{
                .kind = ast::SymbolKind::Variable,
                .name = std::move(name),
                .type = {.kind = kind, .direction = direction}
            };
            gate.parameters.push_back(
                context.addStmt(ast::Stmt{std::move(parameter)}));
        };
        for (unsigned i = 0; i < classical; ++i)
            addParameter(
                ast::Type::Kind::Float,
                ast::Direction::Input,
                "p" + std::to_string(i));
        for (unsigned i = 0; i < quantum; ++i)
            addParameter(
                ast::Type::Kind::Qubit,
                ast::Direction::InOut,
                "q" + std::to_string(i));
        auto* statement = context.addStmt(ast::Stmt{std::move(gate)});
        visitStatement(statement);
    }

    void addBuiltins(ast::Language language)
    {
        addBuiltin("pi", ast::SymbolKind::Constant);
        using Primitive = ast::Stmt::CallableDeclaration::Primitive;
        if (language == ast::Language::QASM2) {
            addPrimitiveGate("U", Primitive::QASM2U, 3, 1);
            addPrimitiveGate("CX", Primitive::QASM2CX, 0, 2);
            for (auto name : {"sin", "cos", "tan", "exp", "ln", "sqrt"})
                addBuiltin(name, ast::SymbolKind::Extern);
            return;
        }
        for (auto name : {"π", "tau", "τ", "euler", "ℇ"})
            addBuiltin(name, ast::SymbolKind::Constant);
        addPrimitiveGate("U", Primitive::QASM3U, 3, 1);
        addPrimitiveGate("gphase", Primitive::QASM3GPhase, 1, 0);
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
        ast::walkChildren(type, [&](ast::Expr*&child) {
            visitExpression(child);
        });
    }

    void visit(ast::Expr &expression, ast::Expr::Name &node)
    { bindName(expression, node); }

    template<typename Node>
    void visit(ast::Expr &, Node &node)
    {
        ast::walkChildren(node, [&](ast::Expr*&child) {
            visitExpression(child);
        });
    }

    void visitExpression(ast::Expr &expression)
    {
        expression.type = nullptr;
        expression.reference = nullptr;
        expression.category = ast::Expr::ValueCategory::Unresolved;
        expression.isConstant = false;
        std::visit(
            [&](auto &node) { visit(expression, node); },
            expression.payload);
    }

    void visitExpression(ast::Expr* expression)
    {
        if (expression) visitExpression(*expression);
    }

    template<typename Declaration>
    ast::Symbol* declare(ast::Stmt &statement, Declaration &declaration)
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
        bool isMutable = false;
        auto direction = ast::Direction::None;
        if constexpr (
            std::is_same_v<Declaration, ast::Stmt::VariableDeclaration>) {
            direction = declaration.type.direction;
            isMutable = declaration.kind == ast::SymbolKind::Variable
                        && !declaration.type.isConst
                        && direction != ast::Direction::Input;
        }
        auto* symbol = context.addSymbol(
            ast::Symbol{
                .name = declaration.name,
                .kind = declaration.kind,
                .declaration = &statement,
                .isMutable = isMutable,
                .direction = direction});
        scope->symbols.try_emplace(symbol->name, symbol);
        scope->declarations.push_back(symbol);
        declaration.symbol = symbol;
        return symbol;
    }

    void
    visit(ast::Stmt &statement, ast::Stmt::VariableDeclaration &declaration)
    {
        declaration.symbol = nullptr;
        // A declaration is not visible within its own type or initializer.
        visitType(declaration.type);
        visitExpression(declaration.initializer);
        declare(statement, declaration);
    }

    void visit(ast::Stmt &statement, ast::Stmt::AliasDeclaration &declaration)
    {
        declaration.symbol = nullptr;
        visitExpression(declaration.initializer);
        declare(statement, declaration);
    }

    void
    visit(ast::Stmt &statement, ast::Stmt::CallableDeclaration &declaration)
    {
        declaration.symbol = nullptr;
        declaration.scope = nullptr;
        if ((declaration.kind == ast::SymbolKind::Gate
             || declaration.kind == ast::SymbolKind::Subroutine)
            && scope->kind != ast::Scope::Kind::Global) {
            diagnose(
                statement.source.Start,
                declaration.kind == ast::SymbolKind::Gate
                    ? "gate declarations require global scope"
                    : "subroutine declarations require global scope");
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
        if (!declaration.body) return;
        // Parameters and the outermost body block share the callable scope.
        if (auto* body =
                std::get_if<ast::Stmt::Block>(&declaration.body->payload)) {
            declaration.body->enclosingScope = scope;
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

    void visit(ast::Stmt &, ast::Stmt::If &node)
    {
        visitExpression(node.condition);
        visitScopedStatement(node.body);
        visitScopedStatement(node.elseBody);
    }

    void visit(ast::Stmt &, ast::Stmt::While &node)
    {
        visitExpression(node.condition);
        visitScopedStatement(node.body);
    }

    void visit(ast::Stmt &, ast::Stmt::For &node)
    {
        visitExpression(node.iterable);
        node.scope = makeScope(ast::Scope::Kind::Block);
        llvm::SaveAndRestore guard(scope, node.scope);
        visitStatement(node.variable);
        visitScopedStatement(node.body);
    }

    void visit(ast::Stmt &, ast::Stmt::Switch &node)
    {
        visitExpression(node.selector);
        for (auto &arm : node.cases) {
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

    void visit(ast::Stmt &, ast::Stmt::Block &node)
    {
        node.scope = makeScope(ast::Scope::Kind::Block);
        llvm::SaveAndRestore guard(scope, node.scope);
        ast::walkChildren(
            node,
            [&](ast::Expr*&child) { visitExpression(child); },
            [&](ast::Stmt*&child) { visitStatement(child); });
    }

    void visit(ast::Stmt &statement, ast::Stmt::Include &node)
    {
        if (node.unit)
            visitUnit(*node.unit);
        else
            diagnose(
                statement.source.Start,
                "include has no resolved compilation unit");
    }

    template<typename Node>
    void visit(ast::Stmt &, Node &node)
    {
        ast::walkChildren(
            node,
            [&](ast::Expr*&child) { visitExpression(child); },
            [&](ast::Stmt*&child) { visitStatement(child); });
    }

    void visitStatement(ast::Stmt* statement)
    {
        if (!statement) return;
        statement->enclosingScope = scope;
        std::visit(
            [&](auto &node) { visit(*statement, node); },
            statement->payload);
    }

public:
    explicit SymbolTableBuilder(ast::ASTContext &context) : context(context) {}

    bool run(ast::CompilationUnit &root)
    {
        unit = &root;
        scope = makeScope(ast::Scope::Kind::Global);
        addBuiltins(root.language);
        visitUnit(root);
        return !hadError;
    }
};

} // namespace

bool bindNames(ast::ASTContext &context, ast::CompilationUnit &root)
{ return SymbolTableBuilder(context).run(root); }

} // namespace quantum::frontend

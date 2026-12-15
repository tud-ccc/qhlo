#include "qasm/ast/AST.h"

#include <doctest/doctest.h>
#include <type_traits>

namespace ast = quantum::frontend::ast;

TEST_CASE("QASM AST owns source and preserves stable node references")
{
    ast::ASTContext context;
    auto unit = context.addUnit(
        ast::Language::QASM2,
        "2.0",
        llvm::MemoryBuffer::getMemBufferCopy("qreg q[1];", "main.qasm"));
    auto name = context.addExpr({ast::Expr::Name{"q"}});
    const auto* address = name;
    auto selection = context.addExpr({
        ast::Expr::Index{name, {}}
    });
    for (unsigned i = 0; i < 2048; ++i)
        context.addExpr({
            ast::Expr::Literal{
                               ast::Expr::LiteralKind::Integer,
                               "18446744073709551616"}
        });
    CHECK(std::get<ast::Expr::Index>(selection->payload).base == address);
    CHECK(std::get<ast::Expr::Name>(address->payload).spelling == "q");
    CHECK(
        context.sources.getMemoryBuffer(unit->sourceBuffer)->getBuffer()
        == "qreg q[1];");
    static_assert(!std::is_convertible_v<ast::Expr*, ast::Stmt*>);
}

TEST_CASE("QASM AST preserves include occurrences and language metadata")
{
    ast::ASTContext context;
    auto main = context.addUnit(
        ast::Language::QASM3,
        "3.0",
        llvm::MemoryBuffer::getMemBufferCopy("", "main.qasm"));
    auto first = context.addUnit(
        ast::Language::QASM3,
        "",
        llvm::MemoryBuffer::getMemBufferCopy("", "gates.inc"));
    auto second = context.addUnit(
        ast::Language::QASM3,
        "",
        llvm::MemoryBuffer::getMemBufferCopy("", "gates.inc"));
    CHECK(first != second);
    auto include = context.addStmt({
        ast::Stmt::Include{"gates.inc", first}
    });
    main->statements.push_back(include);
    CHECK(first->version.empty());
    CHECK(main->language == ast::Language::QASM3);
    CHECK(std::get<ast::Stmt::Include>(include->payload).unit == first);
}

TEST_CASE("QASM AST retains scalar shape, modifiers and symbolic ranges")
{
    ast::ASTContext context;
    ast::Type scalar;
    scalar.kind = ast::Type::Kind::Qubit;
    auto registerType = scalar;
    registerType.shape = {1};
    CHECK(scalar.shape.empty());
    CHECK(registerType.shape.size() == 1);
    auto induction = context.addExpr({ast::Expr::Name{"i"}});
    auto range = context.addExpr({
        ast::Expr::Range{{}, induction, {}}
    });
    CHECK(std::get<ast::Expr::Range>(range->payload).step == induction);
    ast::Stmt::Gate gate;
    gate.modifiers.push_back(
        {ast::Stmt::Gate::Modifier::Kind::Control, {}, {}});
    gate.modifiers.push_back(
        {ast::Stmt::Gate::Modifier::Kind::Inverse, {}, {}});
    auto call = context.addStmt({std::move(gate)});
    const auto &modifiers = std::get<ast::Stmt::Gate>(call->payload).modifiers;
    REQUIRE(modifiers.size() == 2);
    CHECK(modifiers[0].kind == ast::Stmt::Gate::Modifier::Kind::Control);
    CHECK(modifiers[1].kind == ast::Stmt::Gate::Modifier::Kind::Inverse);
}

TEST_CASE("QASM AST shares semantic bindings through non-owning pointers")
{
    ast::ASTContext context;
    ast::Type qubit;
    qubit.kind = ast::Type::Kind::Qubit;
    auto* type = context.addType(std::move(qubit));
    ast::Stmt::VariableDeclaration declaration{};
    declaration.kind = ast::SymbolKind::Variable;
    declaration.name = "q";
    auto* statement = context.addStmt({std::move(declaration)});
    auto* symbol = context.addSymbol(
        {"q",
         ast::SymbolKind::Variable,
         statement,
         type,
         true,
         ast::Direction::None});
    auto* parent = context.addScope({});
    parent->symbols.try_emplace("q", symbol);
    parent->declarations.push_back(symbol);
    ast::Scope child;
    child.parent = parent;
    child.parentDeclarationCount = parent->declarations.size();
    auto* scope = context.addScope(std::move(child));
    auto* name = context.addExpr({ast::Expr::Name{"q"}});
    name->type = type;
    name->symbol = symbol;
    CHECK(scope->parent->symbols.lookup("q") == name->symbol);
    CHECK(name->symbol->declaration == statement);
    CHECK(name->symbol->type == name->type);
    CHECK(scope->parentDeclarationCount == 1);
    CHECK(scope->symbols.empty());
}

namespace {

ast::Symbol* addBinding(
    ast::ASTContext &context,
    ast::Scope &scope,
    const char* name,
    ast::SymbolKind kind)
{
    ast::Symbol symbol{};
    symbol.name = name;
    symbol.kind = kind;
    auto* binding = context.addSymbol(std::move(symbol));
    scope.symbols.try_emplace(name, binding);
    scope.declarations.push_back(binding);
    return binding;
}

} // namespace

TEST_CASE("QASM AST scope lookup respects shadowing and declaration positions")
{
    ast::ASTContext context;
    auto* global = context.addScope({});
    auto* outer = addBinding(context, *global, "x", ast::SymbolKind::Variable);
    ast::Scope block;
    block.parent = global;
    block.parentDeclarationCount = global->declarations.size();
    block.kind = ast::Scope::Kind::Block;
    auto* local = context.addScope(std::move(block));
    CHECK(local->lookupLocal("x") == nullptr);
    CHECK(local->lookup("x") == outer);
    CHECK(local->lookup("missing") == nullptr);
    auto* inner = addBinding(context, *local, "x", ast::SymbolKind::Variable);
    CHECK(local->lookupLocal("x") == inner);
    CHECK(local->lookup("x") == inner);
    CHECK(local->lookup("x", 0) == outer);
    addBinding(context, *global, "later", ast::SymbolKind::Constant);
    CHECK(global->lookup("later") != nullptr);
    CHECK(local->lookup("later") == nullptr);
    CHECK(std::as_const(*local).lookup("x") == inner);
    CHECK(std::as_const(*local).lookupLocal("x") == inner);
    CHECK(std::as_const(*local).lookup("x", 0) == outer);
}

TEST_CASE("QASM AST scope lookup keeps every ancestor's visibility cutoff")
{
    ast::ASTContext context;
    auto* global = context.addScope({});
    auto* outer = addBinding(context, *global, "x", ast::SymbolKind::Constant);
    ast::Scope middle;
    middle.parent = global;
    middle.parentDeclarationCount = global->declarations.size();
    auto* parent = context.addScope(std::move(middle));
    ast::Scope inner;
    inner.parent = parent;
    inner.parentDeclarationCount = parent->declarations.size();
    auto* child = context.addScope(std::move(inner));
    addBinding(context, *parent, "x", ast::SymbolKind::Variable);
    addBinding(context, *global, "late", ast::SymbolKind::Constant);
    CHECK(parent->lookup("x")->kind == ast::SymbolKind::Variable);
    CHECK(child->lookup("x") == outer);
    CHECK(child->lookup("late") == nullptr);
}

TEST_CASE("QASM AST callable scopes restrict captures without losing shadowing")
{
    for (auto kind : {ast::Scope::Kind::Gate, ast::Scope::Kind::Subroutine}) {
        for (auto allowed :
             {ast::SymbolKind::Constant,
              ast::SymbolKind::Gate,
              ast::SymbolKind::Opaque,
              ast::SymbolKind::Subroutine,
              ast::SymbolKind::Extern}) {
            ast::ASTContext context;
            auto* global = context.addScope({});
            addBinding(context, *global, "hidden", ast::SymbolKind::Constant);
            ast::Scope enclosing;
            enclosing.parent = global;
            enclosing.parentDeclarationCount = global->declarations.size();
            auto* parent = context.addScope(std::move(enclosing));
            addBinding(context, *parent, "hidden", ast::SymbolKind::Variable);
            addBinding(context, *parent, "q", ast::SymbolKind::Variable);
            auto* visible = addBinding(context, *parent, "visible", allowed);
            ast::Scope callable;
            callable.kind = kind;
            callable.parent = parent;
            callable.parentDeclarationCount = parent->declarations.size();
            auto* body = context.addScope(std::move(callable));
            CHECK(body->lookup("visible") == visible);
            CHECK(body->lookup("q") == nullptr);
            CHECK(body->lookup("hidden") == nullptr);
            auto* parameter =
                addBinding(context, *body, "q", ast::SymbolKind::Variable);
            CHECK(body->lookup("q") == parameter);
            ast::Scope nested;
            nested.parent = body;
            nested.parentDeclarationCount = body->declarations.size();
            CHECK(nested.lookup("q") == parameter);
            CHECK(nested.lookup("hidden") == nullptr);
        }
    }
}

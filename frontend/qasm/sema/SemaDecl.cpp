#include "qasm/sema/Sema.h"

#include <llvm/ADT/STLExtras.h>
#include <llvm/Support/SaveAndRestore.h>

namespace quantum::frontend::detail {

using Kind = ast::Type::Kind;

void SemanticTypeChecker::typeSyntaxExpressions(ast::TypeSyntax &syntax)
{
    llvm::SaveAndRestore guard(sizeExpression, true);
    ast::walkChildren(syntax, [&](ast::Expr*&child) {
        if (child) typeExpression(child);
    });
}

bool SemanticTypeChecker::validateGateBody(
    ast::Stmt* statement,
    ast::Symbol* gate)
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
    if (auto* declaration =
            std::get_if<ast::Stmt::Declaration>(&statement->payload);
        declaration && declaration->kind == ast::SymbolKind::Alias)
        return true;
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

bool SemanticTypeChecker::validateGate(
    ast::Stmt &statement,
    ast::Stmt::Declaration &gate,
    const ast::Scope &scope)
{
    if (scope.kind != ast::Scope::Kind::Global || !gate.scope
        || gate.scope->parent != &scope) {
        diagnose(
            statement.source.Start,
            "gate declarations require global scope");
        return false;
    }
    if (gate.type.kind != Kind::Void || gate.type.width || gate.type.element
        || !gate.type.dimensions.empty() || gate.type.isConst
        || gate.type.direction != ast::Direction::None || gate.initializer) {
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
            parameter ? std::get_if<ast::Stmt::Declaration>(&parameter->payload)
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
        if (type.kind == Kind::Qubit && type.direction == ast::Direction::InOut)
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

// Returns in branches/loops and before following statements are rejected by
// validateSubroutineBody. Only a terminal return supplies the result value.
static bool hasTerminalReturn(const ast::Stmt* statement)
{
    if (!statement) return false;
    if (auto* exit = std::get_if<ast::Stmt::Exit>(&statement->payload))
        return exit->kind == ast::Stmt::Exit::Kind::Return;
    if (auto* block = std::get_if<ast::Stmt::Block>(&statement->payload))
        return !block->statements.empty()
               && hasTerminalReturn(block->statements.back());
    if (auto* include = std::get_if<ast::Stmt::Include>(&statement->payload))
        return include->unit && !include->unit->statements.empty()
               && hasTerminalReturn(include->unit->statements.back());
    return false;
}

bool SemanticTypeChecker::validateSubroutineBody(
    ast::Stmt* statement,
    bool returnAllowed)
{
    if (!statement) {
        diagnose({}, "missing statement in subroutine body");
        return false;
    }
    const std::vector<ast::Stmt*>* children = nullptr;
    if (auto* block = std::get_if<ast::Stmt::Block>(&statement->payload))
        children = &block->statements;
    if (auto* include = std::get_if<ast::Stmt::Include>(&statement->payload)) {
        if (!include->unit) {
            diagnose(statement->source.Start, "include has no source unit");
            return false;
        }
        children = &include->unit->statements;
    }
    if (children) {
        bool valid = true;
        for (auto [index, child] : llvm::enumerate(*children))
            valid &= validateSubroutineBody(
                child,
                returnAllowed && index + 1 == children->size());
        return valid;
    }
    if (auto* exit = std::get_if<ast::Stmt::Exit>(&statement->payload);
        exit && exit->kind == ast::Stmt::Exit::Kind::Return && !returnAllowed) {
        diagnose(
            statement->source.Start,
            "early returns are not supported; return must terminate the "
            "subroutine body");
        return false;
    }
    if (auto* control = std::get_if<ast::Stmt::Control>(&statement->payload)) {
        if (control->kind == ast::Stmt::Control::Kind::Switch) {
            bool valid = true;
            for (auto &arm : control->cases)
                valid &= validateSubroutineBody(arm.body, false);
            return valid;
        }
        // A return here would exit an enclosing structured operation.
        bool valid = validateSubroutineBody(control->body, false);
        if (control->elseBody)
            valid &= validateSubroutineBody(control->elseBody, false);
        return valid;
    }
    return true;
}

bool SemanticTypeChecker::validateSubroutine(
    ast::Stmt &statement,
    ast::Stmt::Declaration &declaration,
    const ast::Scope &scope)
{
    if (unit->language != ast::Language::QASM3) {
        diagnose(statement.source.Start, "subroutines require OpenQASM 3");
        return false;
    }
    if (scope.kind != ast::Scope::Kind::Global || !declaration.scope
        || declaration.scope->parent != &scope) {
        diagnose(
            statement.source.Start,
            "subroutine declarations require global scope");
        return false;
    }
    if (declaration.initializer || declaration.primitive || !declaration.body
        || !std::holds_alternative<ast::Stmt::Block>(
            declaration.body->payload)) {
        diagnose(
            statement.source.Start,
            "subroutine definition requires a block body and no initializer");
        return false;
    }
    auto &result = declaration.type;
    if (result.kind == Kind::Qubit || result.kind == Kind::Array
        || result.kind == Kind::Callable || result.isConst
        || result.direction != ast::Direction::None || result.rank) {
        diagnose(
            statement.source.Start,
            "subroutine result must be a classical value or void");
        return false;
    }
    for (auto* parameter : declaration.parameters) {
        auto* formal =
            parameter ? std::get_if<ast::Stmt::Declaration>(&parameter->payload)
                      : nullptr;
        if (!formal || formal->kind != ast::SymbolKind::Variable
            || formal->initializer || formal->body || formal->scope
            || !formal->parameters.empty() || formal->primitive
            || formal->type.isConst) {
            diagnose(
                statement.source.Start,
                "invalid subroutine parameter declaration");
            return false;
        }
        auto &type = formal->type;
        bool valid =
            type.kind == Kind::Qubit ? type.direction == ast::Direction::InOut
            : type.kind == Kind::Array
                ? type.direction == ast::Direction::Input
                      || type.direction == ast::Direction::InOut
                : type.kind != Kind::Void && type.kind != Kind::Callable
                      && type.direction == ast::Direction::None;
        if (!valid) {
            diagnose(
                parameter->source.Start,
                "invalid subroutine parameter type or direction");
            return false;
        }
    }
    return validateSubroutineBody(declaration.body);
}

void SemanticTypeChecker::typeAliasDeclaration(
    ast::Stmt &statement,
    ast::Stmt::Declaration &declaration)
{
    if (unit->language != ast::Language::QASM3) {
        diagnose(
            statement.source.Start,
            "alias declarations require OpenQASM 3");
        return;
    }
    if (!declaration.initializer || declaration.body || declaration.scope
        || !declaration.parameters.empty() || declaration.primitive
        || declaration.type.kind != Kind::Void || declaration.type.width
        || declaration.type.element || !declaration.type.dimensions.empty()
        || declaration.type.isConst
        || declaration.type.direction != ast::Direction::None) {
        diagnose(statement.source.Start, "invalid alias declaration");
        return;
    }
    auto before = errorCount;
    auto* type = typeExpression(declaration.initializer);
    if (!type) {
        if (errorCount == before)
            diagnose(
                statement.source.Start,
                "alias source has no resolved type");
        return;
    }
    auto &source = *declaration.initializer;
    if (type->kind != Kind::Qubit
        || source.category != ast::Expr::ValueCategory::Reference
        || !source.reference || !source.reference->extent) {
        diagnose(source.source.Start, "alias requires a quantum reference");
        return;
    }
    declaration.symbol->type = type;
    declaration.symbol->reference = source.reference;
    declaration.symbol->isMutable = false;
}

void SemanticTypeChecker::typeVariableDeclaration(
    ast::Stmt &statement,
    ast::Stmt::Declaration &declaration,
    const ast::Scope &scope)
{
    // Quantum and array parameters are references, rather than allocations.
    if (scope.kind != ast::Scope::Kind::Global
        && declaration.type.direction == ast::Direction::None
        && (declaration.type.kind == Kind::Qubit
            || declaration.type.kind == Kind::Array)) {
        diagnose(
            statement.source.Start,
            "qubit and array allocations require global scope");
        return;
    }
    auto* symbol = declaration.symbol;
    symbol->type = resolveType(declaration.type, statement.source.Start);
    if (!symbol->type) return;
    typeSyntaxExpressions(declaration.type);
    if (symbol->type->kind == Kind::Qubit) {
        auto count =
            symbol->type->shape.empty() ? uint64_t(1) : *symbol->type->shape[0];
        symbol->parameterOf = declaration.type.direction == ast::Direction::None
                                  ? nullptr
                                  : callable;
        symbol->reference = context.addReference(
            ast::ReferenceView{
                {{symbol, 0, 1, static_cast<int64_t>(count - 1)}},
                count});
    }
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
        constant ? Conversion::ConstantInitializer : Conversion::Assignment);
}

void SemanticTypeChecker::typeCallableDeclaration(
    ast::Stmt &statement,
    ast::Stmt::Declaration &declaration)
{
    auto* symbol = declaration.symbol;
    llvm::SaveAndRestore guard(callable, symbol);
    ast::Type type;
    type.kind = ast::Type::Kind::Callable;
    for (auto* parameter : declaration.parameters) {
        if (!parameter) {
            diagnose(statement.source.Start, "missing callable parameter");
            return;
        }
        visitStatement(parameter, *declaration.scope);
        auto* formal = std::get_if<ast::Stmt::Declaration>(&parameter->payload);
        if (!formal || !formal->symbol || !formal->symbol->type) return;
        formal->symbol->parameterOf = symbol;
        type.parameters.push_back(formal->symbol->type);
        type.directions.push_back(formal->type.direction);
    }
    type.result = resolveType(declaration.type, statement.source.Start, true);
    if (!type.result) return;
    typeSyntaxExpressions(declaration.type);
    symbol->type = context.addType(std::move(type));
    visitStatement(declaration.body, *declaration.scope);
    if (declaration.kind == ast::SymbolKind::Subroutine
        && symbol->type->result->kind != Kind::Void
        && !hasTerminalReturn(declaration.body))
        diagnose(
            statement.source.Start,
            "non-void subroutine may reach the end without returning a value");
}

void SemanticTypeChecker::visitDeclaration(
    ast::Stmt &statement,
    ast::Stmt::Declaration &declaration,
    const ast::Scope &scope)
{
    auto* symbol = declaration.symbol;
    if (!symbol) return;
    symbol->type = nullptr;
    symbol->reference = nullptr;
    symbol->parameterOf = nullptr;
    if (declaration.kind == ast::SymbolKind::Gate
        && !validateGate(statement, declaration, scope))
        return;
    if (declaration.kind == ast::SymbolKind::Subroutine
        && !validateSubroutine(statement, declaration, scope))
        return;
    if (declaration.kind == ast::SymbolKind::Alias) {
        typeAliasDeclaration(statement, declaration);
        return;
    }
    if (declaration.scope)
        typeCallableDeclaration(statement, declaration);
    else
        typeVariableDeclaration(statement, declaration, scope);
}

void SemanticTypeChecker::visit(
    ast::Stmt &statement,
    ast::Stmt::Declaration &node,
    const ast::Scope &scope)
{ visitDeclaration(statement, node, scope); }

} // namespace quantum::frontend::detail

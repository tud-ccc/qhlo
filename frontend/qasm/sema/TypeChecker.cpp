#include "qasm/sema/TypeChecker.h"

#include "qasm/sema/Sema.h"

#include <llvm/Support/SaveAndRestore.h>

namespace quantum::frontend::detail {

void SemanticTypeChecker::diagnose(
    llvm::SMLoc location,
    const llvm::Twine &message)
{
    if (!location.isValid())
        location = llvm::SMLoc::getFromPointer(
            context.sources.getMemoryBuffer(unit->sourceBuffer)
                ->getBufferStart());
    context.sources.PrintMessage(location, llvm::SourceMgr::DK_Error, message);
    hadError = true;
    ++errorCount;
}

void SemanticTypeChecker::visitUnit(ast::CompilationUnit &included)
{
    llvm::SaveAndRestore guard(unit, &included);
    for (auto* statement : included.statements) visitStatement(statement);
}

void SemanticTypeChecker::visit(ast::Stmt &statement, ast::Stmt::Include &node)
{
    if (node.unit) visitUnit(*node.unit);
}

void SemanticTypeChecker::visitStatement(ast::Stmt* statement)
{
    if (statement)
        std::visit(
            [&](auto &node) { visit(*statement, node); },
            statement->payload);
}

SemanticTypeChecker::SemanticTypeChecker(ast::ASTContext &context)
        : context(context),
          constantEvaluator(
              [this](llvm::SMLoc location, const llvm::Twine &message) {
                  diagnose(location, message);
              },
              [this](ast::TypeSyntax &type, llvm::SMLoc location) {
                  return resolveType(type, location);
              })
{}

bool SemanticTypeChecker::run(ast::CompilationUnit &root)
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

} // namespace quantum::frontend::detail

namespace quantum::frontend {
bool checkTypes(ast::ASTContext &context, ast::CompilationUnit &root)
{ return detail::SemanticTypeChecker(context).run(root); }
} // namespace quantum::frontend

//===---- ASTWalk.h - Shared QASM AST Child Traversal ----------------===//
//
// @author  Lars Schütze (lars.schuetze@tu-dresden.de)
//===----------------------------------------------------------------------===//

#ifndef QUANTUM_MLIR_FRONTEND_QASM_AST_ASTWALK_H
#define QUANTUM_MLIR_FRONTEND_QASM_AST_ASTWALK_H

#include "qasm/ast/AST.h"

#include <llvm/ADT/STLFunctionalExtras.h>

namespace quantum::frontend::ast {

using ExprVisitor = llvm::function_ref<void(Expr*&)>;
using StmtVisitor = llvm::function_ref<void(Stmt*&)>;

inline void walkChildren(TypeSyntax &type, ExprVisitor visit)
{
    if (type.element) walkChildren(*type.element, visit);
    visit(type.width);
    visit(type.rank);
    for (auto*&dimension : type.dimensions) visit(dimension);
}

inline void walkChildren(Expr::Literal &, ExprVisitor) {}
inline void walkChildren(Expr::Name &, ExprVisitor) {}
inline void walkChildren(Expr::Unary &node, ExprVisitor visit)
{ visit(node.operand); }
inline void walkChildren(Expr::Binary &node, ExprVisitor visit)
{
    visit(node.lhs);
    visit(node.rhs);
}
inline void walkChildren(Expr::Call &node, ExprVisitor visit)
{
    visit(node.callee);
    for (auto*&argument : node.arguments) visit(argument);
    for (auto*&operand : node.operands) visit(operand);
}
inline void walkChildren(Expr::Cast &node, ExprVisitor visit)
{
    walkChildren(node.type, visit);
    visit(node.operand);
}
inline void walkChildren(Expr::Measure &node, ExprVisitor visit)
{ visit(node.operand); }
inline void walkChildren(Expr::Index &node, ExprVisitor visit)
{
    visit(node.base);
    for (auto*&selector : node.selectors) visit(selector);
}
inline void walkChildren(Expr::Range &node, ExprVisitor visit)
{
    visit(node.start);
    visit(node.step);
    visit(node.stop);
}
inline void walkChildren(Expr::Aggregate &node, ExprVisitor visit)
{
    for (auto*&element : node.elements) visit(element);
}

inline void walkChildren(Expr &expression, ExprVisitor visit)
{
    std::visit(
        [&](auto &node) { walkChildren(node, visit); },
        expression.payload);
}

// Scope-creating declarations and includes require pass-specific traversal.
inline void walkChildren(Stmt::Block &node, ExprVisitor, StmtVisitor visit)
{
    for (auto*&statement : node.statements) visit(statement);
}
inline void walkChildren(Stmt::Assignment &node, ExprVisitor visit, StmtVisitor)
{
    visit(node.target);
    visit(node.value);
}
inline void walkChildren(Stmt::Gate &node, ExprVisitor visit, StmtVisitor)
{
    visit(node.callee);
    for (auto*&parameter : node.parameters) visit(parameter);
    for (auto*&operand : node.operands) visit(operand);
    for (auto &modifier : node.modifiers) visit(modifier.argument);
}
inline void walkChildren(Stmt::Expression &node, ExprVisitor visit, StmtVisitor)
{ visit(node.expression); }
inline void walkChildren(Stmt::Reset &node, ExprVisitor visit, StmtVisitor)
{ visit(node.operand); }
inline void walkChildren(Stmt::Barrier &node, ExprVisitor visit, StmtVisitor)
{
    for (auto*&operand : node.operands) visit(operand);
}
inline void walkChildren(Stmt::Return &node, ExprVisitor visit, StmtVisitor)
{ visit(node.value); }
inline void walkChildren(Stmt::Break &, ExprVisitor, StmtVisitor) {}
inline void walkChildren(Stmt::Continue &, ExprVisitor, StmtVisitor) {}
inline void walkChildren(Stmt::End &, ExprVisitor, StmtVisitor) {}
inline void
walkChildren(Stmt::If &node, ExprVisitor expression, StmtVisitor statement)
{
    expression(node.condition);
    statement(node.body);
    statement(node.elseBody);
}
inline void
walkChildren(Stmt::While &node, ExprVisitor expression, StmtVisitor statement)
{
    expression(node.condition);
    statement(node.body);
}
inline void
walkChildren(Stmt::For &node, ExprVisitor expression, StmtVisitor statement)
{
    expression(node.iterable);
    statement(node.variable);
    statement(node.body);
}
inline void
walkChildren(Stmt::Switch &node, ExprVisitor expression, StmtVisitor statement)
{
    expression(node.selector);
    for (auto &arm : node.cases) {
        for (auto*&label : arm.labels) expression(label);
        statement(arm.body);
    }
}

} // namespace quantum::frontend::ast

#endif // QUANTUM_MLIR_FRONTEND_QASM_AST_ASTWALK_H

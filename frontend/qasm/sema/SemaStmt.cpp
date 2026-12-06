#include "qasm/sema/Sema.h"

#include <llvm/ADT/STLExtras.h>

namespace quantum::frontend::detail {

using Kind = ast::Type::Kind;

bool SemanticTypeChecker::isWritable(const ast::Expr &expression) const
{
    if (expression.category != ast::Expr::ValueCategory::MutableStorage)
        return false;
    if (std::holds_alternative<ast::Expr::Name>(expression.payload))
        return expression.symbol && expression.symbol->isMutable;
    if (auto* index = std::get_if<ast::Expr::Index>(&expression.payload))
        return index->base && isWritable(*index->base);
    return false;
}

void SemanticTypeChecker::visit(
    ast::Stmt &statement,
    ast::Stmt::Assignment &assignment)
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
    if (std::holds_alternative<ast::Expr::Measure>(assignment.value->payload)) {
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

std::optional<SemanticTypeChecker::ScalarQubit>
SemanticTypeChecker::scalarQubit(ast::Expr &expression)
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

ast::Type* SemanticTypeChecker::checkGateSignature(
    ast::Stmt &statement,
    ast::Stmt::Gate &call)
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
            || (formal->kind != Kind::Float && formal->kind != Kind::Qubit)) {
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

bool SemanticTypeChecker::checkGateParameters(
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

void SemanticTypeChecker::checkScalarGateOperands(
    ast::Stmt &statement,
    ast::Stmt::Gate &call)
{
    std::vector<ScalarQubit> operands;
    for (auto*&operand : call.operands) {
        if (!operand) {
            diagnose(statement.source.Start, "missing gate operand expression");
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

void SemanticTypeChecker::visit(ast::Stmt &statement, ast::Stmt::Gate &call)
{
    auto* signature = checkGateSignature(statement, call);
    if (!signature) return;
    if (!checkGateParameters(statement, call, *signature)) return;
    checkScalarGateOperands(statement, call);
}

} // namespace quantum::frontend::detail

#include "qasm/sema/Sema.h"

#include <algorithm>
#include <llvm/ADT/DenseSet.h>
#include <llvm/ADT/STLExtras.h>
#include <llvm/ADT/SmallVector.h>
#include <llvm/Support/SaveAndRestore.h>

namespace quantum::frontend::detail {

using Kind = ast::Type::Kind;

static bool isQASM2QuantumOperation(const ast::Stmt* statement)
{
    if (!statement) return false;
    if (std::holds_alternative<ast::Stmt::Gate>(statement->payload))
        return true;
    if (auto* action = std::get_if<ast::Stmt::Action>(&statement->payload))
        return action->kind == ast::Stmt::Action::Kind::Reset;
    auto* assignment = std::get_if<ast::Stmt::Assignment>(&statement->payload);
    return assignment && !assignment->compound && assignment->value
           && std::holds_alternative<ast::Expr::Measure>(
               assignment->value->payload);
}

void SemanticTypeChecker::checkQASM2Condition(ast::Expr* condition)
{
    auto* equality = condition
                         ? std::get_if<ast::Expr::Binary>(&condition->payload)
                         : nullptr;
    auto* literal =
        equality && equality->rhs
            ? std::get_if<ast::Expr::Literal>(&equality->rhs->payload)
            : nullptr;
    if (!equality || equality->op != ast::Expr::Operator::Equal
        || !equality->lhs
        || !std::holds_alternative<ast::Expr::Name>(equality->lhs->payload)
        || !literal || literal->kind != ast::Expr::LiteralKind::Integer
        || literal->spelling.empty()
        || !llvm::all_of(literal->spelling, [](char c) {
               return c >= '0' && c <= '9';
           })) {
        diagnose(
            condition ? condition->source.Start : llvm::SMLoc{},
            "OpenQASM 2 condition requires register equality against a "
            "nonnegative decimal integer literal");
        return;
    }
    auto* type = typeExpression(equality->lhs);
    if (!type) return;
    if (type->kind != Kind::Bit || type->width || type->element
        || type->shape.size() != 1 || !type->shape[0] || !*type->shape[0]
        || !equality->lhs->symbol
        || equality->lhs->symbol->kind != ast::SymbolKind::Variable
        || equality->lhs->category
               != ast::Expr::ValueCategory::MutableStorage) {
        diagnose(
            equality->lhs->source.Start,
            "OpenQASM 2 condition requires a classical register");
        return;
    }
    // Condition literals are integers, unlike QASM2 gate-parameter arithmetic.
    // Keep the whole register and exact literal for little-endian comparison:
    // bit c[0] is the least significant bit. No truthiness or truncating cast.
    {
        llvm::SaveAndRestore guard(sizeExpression, true);
        if (!typeExpression(equality->rhs)) return;
    }
    auto value = constantEvaluator.evaluateInteger(*equality->rhs);
    if (!value) return;
    if (value->isNegative() || value->getActiveBits() > *type->shape[0]) {
        diagnose(
            equality->rhs->source.Start,
            "OpenQASM 2 comparison integer does not fit the classical "
            "register");
        return;
    }
    condition->type = scalar(Kind::Bool);
    condition->category = ast::Expr::ValueCategory::Value;
    condition->isConstant = false;
    condition->reference = nullptr;
}

void SemanticTypeChecker::checkQASM3Condition(ast::Expr*&condition)
{
    if (!condition) {
        diagnose({}, "missing OpenQASM 3 condition");
        return;
    }
    auto before = errorCount;
    auto* type = typeExpression(condition);
    if (!type) {
        if (errorCount == before)
            diagnose(condition->source.Start, "condition has no resolved type");
        return;
    }
    // Scalar bits are interchangeable with bool; bit[1] remains a register.
    if (!boolean(*type)) {
        diagnose(
            condition->source.Start,
            "condition requires a bool or a scalar bit");
        return;
    }
    convert(condition, *scalar(Kind::Bool), Conversion::Promotion);
}

bool SemanticTypeChecker::checkForRange(
    ast::Expr &iterable,
    ast::Expr::Range &range,
    ast::Type &target)
{
    if (!range.start || !range.stop) {
        diagnose(
            iterable.source.Start,
            "for range requires start and stop bounds");
        return false;
    }
    auto* element = commonNumeric(*range.start->type, *range.stop->type);
    if (!element || !integer(*element)) return false;
    // Endpoint promotion defines the range's element type. The step retains
    // its signed type, including a negative step for unsigned endpoints.
    for (auto** endpoint : {&range.start, &range.stop})
        if (!convert(
                *endpoint,
                *element,
                (*endpoint)->isConstant ? Conversion::ConstantInitializer
                                        : Conversion::Promotion))
            return false;
    iterable.type->element = element;
    if (!integer(target) && target.kind != Kind::Bit) {
        ast::Expr value{ast::Expr::Name{}, iterable.source};
        value.type = element;
        if (!checkConversion(&value, target, Conversion::Promotion))
            return false;
    }
    for (auto* bound : {range.start, range.step, range.stop}) {
        if (bound
            && (!bound->isConstant
                || !ConstantEvaluator::canEvaluateInteger(*bound))) {
            diagnose(
                bound->source.Start,
                "runtime for range bounds or steps are not supported yet");
            return false;
        }
    }
    auto first = constantEvaluator.evaluateInteger(*range.start);
    auto stop = constantEvaluator.evaluateInteger(*range.stop);
    auto step = range.step ? constantEvaluator.evaluateInteger(*range.step)
                           : std::optional<llvm::APInt>(llvm::APInt(2, 1));
    if (!first || !stop || !step) return false;
    if (step->isZero()) {
        diagnose(range.step->source.Start, "for range step must not be zero");
        return false;
    }
    unsigned width =
        std::max(
            {first->getBitWidth(), stop->getBitWidth(), step->getBitWidth()})
        + 2;
    auto startValue = first->sext(width);
    auto stopValue = stop->sext(width);
    auto stepValue = step->sext(width);
    bool descending = stepValue.isNegative();
    bool empty =
        descending ? startValue.slt(stopValue) : startValue.sgt(stopValue);
    if (empty) return true;
    auto distance =
        descending ? startValue - stopValue : stopValue - startValue;
    auto magnitude = descending ? -stepValue : stepValue;
    auto last = startValue + stepValue * distance.udiv(magnitude);
    if (integer(target) || target.kind == Kind::Bit) {
        uint64_t targetWidth =
            target.kind == Kind::Bit ? 1 : target.getScalarWidth();
        auto fits = [&](const llvm::APInt &value) {
            return target.kind != Kind::Int
                       ? !value.isNegative()
                             && value.getActiveBits() <= targetWidth
                       : value.isSignedIntN(static_cast<unsigned>(targetWidth));
        };
        if (!fits(startValue) || !fits(last)) {
            diagnose(
                iterable.source.Start,
                "for range value is outside the loop variable's range");
            return false;
        }
        return true;
    }
    return true;
}

bool SemanticTypeChecker::checkForIterable(
    ast::Expr &iterable,
    ast::Type &target)
{
    if (auto* range = std::get_if<ast::Expr::Range>(&iterable.payload))
        return checkForRange(iterable, *range, target);
    if (auto* set = std::get_if<ast::Expr::Aggregate>(&iterable.payload);
        set && set->kind == ast::Expr::Aggregate::Kind::Set) {
        bool valid = true;
        iterable.isConstant = true;
        for (auto*&element : set->elements) {
            valid &= convert(
                element,
                target,
                element->isConstant ? Conversion::ConstantInitializer
                                    : Conversion::Promotion);
            iterable.isConstant &= element->isConstant;
        }
        iterable.type = context.addType(
            ast::Type{
                .kind = Kind::Array,
                .element = &target,
                .shape = {set->elements.size()}});
        iterable.category = ast::Expr::ValueCategory::Value;
        return valid;
    }
    auto* type = iterable.type;
    if ((type->kind != Kind::Bit && type->kind != Kind::Array)
        || type->shape.size() != 1 || !type->shape[0]
        || (type->kind == Kind::Array && !type->element)) {
        diagnose(
            iterable.source.Start,
            "for iterable requires a statically sized one-dimensional "
            "classical bit register or array");
        return false;
    }
    ast::Expr value{ast::Expr::Name{}, iterable.source};
    value.type = type->kind == Kind::Bit ? scalar(Kind::Bit) : type->element;
    return checkConversion(&value, target, Conversion::Promotion);
}

void SemanticTypeChecker::checkFor(
    ast::Stmt &statement,
    ast::Stmt::Control &control,
    const ast::Scope &scope)
{
    auto* variable =
        control.variable
            ? std::get_if<ast::Stmt::Declaration>(&control.variable->payload)
            : nullptr;
    if (!control.iterable || !control.body || !variable || !control.scope
        || control.scope->parent != &scope || control.condition
        || control.elseBody || !control.cases.empty()
        || variable->kind != ast::SymbolKind::Variable || !variable->symbol
        || variable->initializer || variable->body || variable->scope
        || !variable->parameters.empty() || variable->primitive
        || variable->type.isConst
        || variable->type.direction != ast::Direction::None
        || !variable->type.dimensions.empty() || variable->type.rank
        || variable->type.kind == Kind::Qubit
        || variable->type.kind == Kind::Array) {
        diagnose(
            statement.source.Start,
            "invalid OpenQASM 3 for structure or loop variable");
        return;
    }
    // Sets here contain scalar iteration values, rather than index selectors.
    // Type the iterable before resolving or introducing the loop variable.
    auto* set = std::get_if<ast::Expr::Aggregate>(&control.iterable->payload);
    bool valid = true;
    if (set && set->kind == ast::Expr::Aggregate::Kind::Set) {
        if (set->elements.empty()) {
            diagnose(
                control.iterable->source.Start,
                "for set must not be empty");
            valid = false;
        }
        for (auto*&element : set->elements)
            if (!element) {
                diagnose(
                    control.iterable->source.Start,
                    "missing for set element");
                valid = false;
            } else if (!typeExpression(element))
                valid = false;
    } else {
        valid = typeExpression(control.iterable) != nullptr;
    }
    visitStatement(control.variable, *control.scope);
    auto* target = variable->symbol->type;
    if (!target) return;
    if ((!numeric(*target) && target->kind != Kind::Bit)
        || !target->shape.empty()) {
        diagnose(
            control.variable->source.Start,
            "for variable requires a classical scalar type");
        return;
    }
    if (valid) checkForIterable(*control.iterable, *target);
    // Assignments to the copy do not alter the iterable or its next element.
    visitScopedStatement(control.body, *control.scope);
}

bool SemanticTypeChecker::checkSwitchLabel(
    ast::Expr*&label,
    ast::Type* selector)
{
    if (!typeExpression(label)) return false;
    if (!integer(*label->type) || !label->isConstant) {
        diagnose(
            label->source.Start,
            "switch case label requires a compile-time integer");
        return false;
    }
    if (!ConstantEvaluator::canEvaluateInteger(*label)) {
        diagnose(
            label->source.Start,
            "switch case integer expression is not supported yet");
        return false;
    }
    // Constant-initializer conversion checks representability before creating
    // the implicit cast. Explicit casts within the label may still truncate.
    return selector
           && convert(label, *selector, Conversion::ConstantInitializer);
}

void SemanticTypeChecker::checkSwitch(
    ast::Stmt &statement,
    ast::Stmt::Control &control,
    const ast::Scope &scope)
{
    if (control.body || control.elseBody || control.variable
        || control.iterable)
        diagnose(statement.source.Start, "invalid fields in OpenQASM 3 switch");
    ast::Type* selector = nullptr;
    if (!control.condition)
        diagnose(statement.source.Start, "switch requires a selector");
    else {
        auto before = errorCount;
        selector = typeExpression(control.condition);
        if (!selector && errorCount == before)
            diagnose(
                control.condition->source.Start,
                "switch selector has no resolved type");
        if (selector && !integer(*selector)) {
            diagnose(
                control.condition->source.Start,
                "switch selector requires a scalar int or uint without "
                "implicit conversion");
            selector = nullptr;
        }
    }
    llvm::DenseSet<llvm::APInt> labels;
    bool hasDefault = false, hasCase = false;
    for (auto &arm : control.cases) {
        auto location =
            arm.body ? arm.body->source.Start : statement.source.Start;
        if (arm.isDefault != arm.labels.empty())
            diagnose(
                location,
                "switch arm labels do not match case/default syntax");
        if (arm.isDefault) {
            if (hasDefault)
                diagnose(location, "switch has multiple default arms");
            hasDefault = true;
        } else {
            hasCase = true;
        }
        for (auto*&label : arm.labels) {
            if (!label) {
                diagnose(location, "missing switch case label");
                continue;
            }
            if (!checkSwitchLabel(label, selector)) continue;
            auto value = constantEvaluator.evaluateInteger(*label);
            if (!value) continue;
            auto key = value->sextOrTrunc(
                static_cast<unsigned>(selector->getScalarWidth()));
            if (!labels.insert(std::move(key)).second)
                diagnose(label->source.Start, "duplicate switch case value");
        }
        if (!arm.body
            || !std::holds_alternative<ast::Stmt::Block>(arm.body->payload))
            diagnose(location, "switch arm requires a block body");
        // Every arm is checked independently, with no fallthrough or pruning
        // based on a constant selector, including an invalid selector.
        visitScopedStatement(arm.body, scope);
    }
    if (!hasCase)
        diagnose(
            statement.source.Start,
            "switch requires at least one case arm");
}

void SemanticTypeChecker::visit(
    ast::Stmt &statement,
    ast::Stmt::Control &control,
    const ast::Scope &scope)
{
    if (unit->language != ast::Language::QASM2) {
        if (control.kind == ast::Stmt::Control::Kind::If) {
            if (control.variable || control.iterable || !control.cases.empty())
                diagnose(
                    statement.source.Start,
                    "invalid fields in OpenQASM 3 if");
            checkQASM3Condition(control.condition);
            if (!control.body)
                diagnose(
                    statement.source.Start,
                    "OpenQASM 3 if requires a body");
            // Both branches must be valid even for a constant condition.
            visitScopedStatement(control.body, scope);
            visitScopedStatement(control.elseBody, scope);
            return;
        }
        if (control.kind == ast::Stmt::Control::Kind::While) {
            if (control.elseBody || control.variable || control.iterable
                || !control.cases.empty())
                diagnose(
                    statement.source.Start,
                    "invalid fields in OpenQASM 3 while");
            checkQASM3Condition(control.condition);
            if (!control.body)
                diagnose(
                    statement.source.Start,
                    "OpenQASM 3 while requires a body");
            // Retain the runtime condition and check even an unreachable body.
            visitScopedStatement(control.body, scope);
            return;
        }
        if (control.kind == ast::Stmt::Control::Kind::For) {
            checkFor(statement, control, scope);
            return;
        }
        checkSwitch(statement, control, scope);
        return;
    }
    if (control.kind != ast::Stmt::Control::Kind::If || control.elseBody
        || control.variable || control.iterable || !control.cases.empty()) {
        diagnose(
            statement.source.Start,
            "OpenQASM 2 only supports if without else or loop fields");
        return;
    }
    checkQASM2Condition(control.condition);
    if (!isQASM2QuantumOperation(control.body)) {
        diagnose(
            statement.source.Start,
            "OpenQASM 2 if body requires a gate, measurement or reset");
        return;
    }
    // Checking never depends on the register's initial or measured value.
    visitScopedStatement(control.body, scope);
}

void SemanticTypeChecker::visit(
    ast::Stmt &statement,
    ast::Stmt::Exit &node,
    const ast::Scope &)
{
    if (node.kind != ast::Stmt::Exit::Kind::Return) {
        diagnose(
            statement.source.Start,
            "early-exit statements are not supported");
        return;
    }
    if (!callable || callable->kind != ast::SymbolKind::Subroutine
        || !callable->type || !callable->type->result) {
        diagnose(statement.source.Start, "return requires a subroutine body");
        return;
    }
    auto* result = callable->type->result;
    if (result->kind == Kind::Void) {
        if (node.value)
            diagnose(
                statement.source.Start,
                "void subroutine cannot return a value");
        return;
    }
    if (!node.value) {
        diagnose(
            statement.source.Start,
            "non-void subroutine must return a value");
        return;
    }
    if (typeExpression(node.value, result))
        convert(node.value, *result, Conversion::Assignment);
}

static bool containsMeasurement(ast::Expr &expression)
{
    if (std::holds_alternative<ast::Expr::Measure>(expression.payload))
        return true;
    bool found = false;
    ast::walkChildren(expression, [&](ast::Expr*&child) {
        if (child && !found) found = containsMeasurement(*child);
    });
    return found;
}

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

void SemanticTypeChecker::checkCompoundAssignment(
    ast::Stmt &statement,
    ast::Stmt::Assignment &assignment)
{
    using Op = ast::Expr::Operator;
    if (unit->language != ast::Language::QASM3) {
        diagnose(
            statement.source.Start,
            "compound assignment requires OpenQASM 3");
        return;
    }
    switch (*assignment.compound) {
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
    default:
        diagnose(
            statement.source.Start,
            "invalid compound assignment operator");
        return;
    }
    if (containsMeasurement(*assignment.value)) {
        diagnose(
            assignment.value->source.Start,
            "measurement compound assignment is not supported");
        return;
    }
    // This temporary operation reuses the typed target without retaining a
    // second access or replacing the writable target with a value cast.
    ast::Expr operation{
        ast::Expr::Binary{
                          *assignment.compound,
                          assignment.target,
                          assignment.value},
        statement.source
    };
    auto &binary = std::get<ast::Expr::Binary>(operation.payload);
    operation.type = typeBinary(operation, binary);
    if (!operation.type) return;
    if (!checkConversion(
            &operation,
            *assignment.target->type,
            Conversion::Assignment))
        return;
    assignment.value = binary.rhs;
    assignment.compoundType = operation.type;
}

void SemanticTypeChecker::visit(
    ast::Stmt &statement,
    ast::Stmt::Assignment &assignment,
    const ast::Scope &)
{
    if (!assignment.target || !assignment.value) {
        diagnose(
            statement.source.Start,
            "assignment requires a target and a value");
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
    if (assignment.compound) {
        checkCompoundAssignment(statement, assignment);
        return;
    }
    if (!typeExpression(assignment.value, target)) return;
    convert(assignment.value, *target, Conversion::Assignment);
}

bool SemanticTypeChecker::checkQuantumReference(
    ast::Expr*&operand,
    llvm::StringRef operation)
{
    auto errorBefore = errorCount;
    auto* type = typeExpression(operand);
    if (!type) {
        if (errorCount == errorBefore)
            diagnose(
                operand->source.Start,
                operation + " operand has no resolved type");
        return false;
    }
    if (type->kind != Kind::Qubit
        || operand->category != ast::Expr::ValueCategory::Reference) {
        diagnose(
            operand->source.Start,
            operation + " requires a quantum reference");
        return false;
    }
    if (type->width || type->element || type->shape.size() > 1
        || (!type->shape.empty() && !type->shape[0])) {
        diagnose(
            operand->source.Start,
            operation + " requires a scalar qubit or a statically sized qubit register");
        return false;
    }
    return true;
}

void SemanticTypeChecker::checkReset(
    ast::Stmt &statement,
    ast::Stmt::Action &action)
{
    if (action.operands.size() != 1 || !action.operands[0]) {
        diagnose(statement.source.Start, "reset requires exactly one operand");
        return;
    }
    checkQuantumReference(action.operands[0], "reset");
}

void SemanticTypeChecker::checkBarrier(
    ast::Stmt &statement,
    ast::Stmt::Action &action)
{
    if (action.operands.empty() && unit->language != ast::Language::QASM3) {
        diagnose(
            statement.source.Start,
            "OpenQASM 2 barrier requires operands");
        return;
    }
    // Repeated and overlapping references impose the same ordering constraint.
    for (auto*&operand : action.operands) {
        if (!operand) {
            diagnose(statement.source.Start, "missing barrier operand");
            return;
        }
        if (!checkQuantumReference(operand, "barrier")) return;
    }
}

void SemanticTypeChecker::visit(
    ast::Stmt &statement,
    ast::Stmt::Action &action,
    const ast::Scope &)
{
    if (action.kind == ast::Stmt::Action::Kind::Reset) {
        checkReset(statement, action);
        return;
    }
    if (action.kind == ast::Stmt::Action::Kind::Barrier) {
        checkBarrier(statement, action);
        return;
    }
    if (action.kind != ast::Stmt::Action::Kind::Expression) {
        diagnose(statement.source.Start, "unsupported action");
        return;
    }
    if (unit->language != ast::Language::QASM3) {
        diagnose(
            statement.source.Start,
            "expression actions require OpenQASM 3");
        return;
    }
    if (action.operands.size() != 1 || !action.operands[0]) {
        diagnose(
            statement.source.Start,
            "expression action requires exactly one operand");
        return;
    }
    auto*&expression = action.operands[0];
    if (std::holds_alternative<ast::Expr::Measure>(expression->payload)) {
        typeExpression(expression);
        return;
    }
    if (std::holds_alternative<ast::Expr::Call>(expression->payload)) {
        if (!typeExpression(expression)) return;
        auto &call = std::get<ast::Expr::Call>(expression->payload);
        if (!call.callee->symbol
            || call.callee->symbol->kind != ast::SymbolKind::Subroutine)
            diagnose(
                statement.source.Start,
                "only subroutine calls may be used as call statements");
        return;
    }
    diagnose(statement.source.Start, "unsupported expression action");
}

bool SemanticTypeChecker::checkGateModifiers(
    ast::Stmt::Gate &call,
    size_t &quantum)
{
    using Modifier = ast::Stmt::Gate::Modifier;
    if (!call.modifiers.empty() && unit->language != ast::Language::QASM3) {
        diagnose(
            call.modifiers.front().source.Start,
            "gate modifiers require OpenQASM 3");
        return false;
    }
    // The list remains in outer-to-inner source order. Only controls change
    // arity; every resulting operand uses the ordinary broadcast contract.
    for (auto &modifier : call.modifiers) {
        switch (modifier.kind) {
        case Modifier::Kind::Inverse:
            if (modifier.argument) {
                diagnose(
                    modifier.source.Start,
                    "inv does not accept an argument");
                return false;
            }
            break;
        case Modifier::Kind::Power:
            if (!modifier.argument) {
                diagnose(modifier.source.Start, "pow requires an exponent");
                return false;
            }
            if (!typeExpression(modifier.argument)) return false;
            if (!integer(*modifier.argument->type)
                && (modifier.argument->type->kind != Kind::Float
                    || !modifier.argument->type->shape.empty())) {
                diagnose(
                    modifier.argument->source.Start,
                    "pow exponent must be a scalar integer or float");
                return false;
            }
            if (!convert(
                    modifier.argument,
                    *scalar(Kind::Float, 64),
                    Conversion::Promotion))
                return false;
            break;
        case Modifier::Kind::Control:
        case Modifier::Kind::NegativeControl:
        {
            uint64_t count = 1;
            if (modifier.argument) {
                auto* type = typeExpression(modifier.argument);
                if (!type) return false;
                if (!integer(*type) || !modifier.argument->isConstant) {
                    diagnose(
                        modifier.argument->source.Start,
                        "control count must be a positive compile-time "
                        "integer");
                    return false;
                }
                auto value =
                    constantEvaluator.evaluateInteger(*modifier.argument);
                if (!value) return false;
                if (value->isNegative() || value->isZero()) {
                    diagnose(
                        modifier.argument->source.Start,
                        "control count must be a positive compile-time "
                        "integer");
                    return false;
                }
                if (value->getActiveBits() > 64) {
                    diagnose(
                        modifier.source.Start,
                        "controlled gate arity exceeds the supported range");
                    return false;
                }
                count = value->getZExtValue();
            }
            if (count > SIZE_MAX - quantum) {
                diagnose(
                    modifier.source.Start,
                    "controlled gate arity exceeds the supported range");
                return false;
            }
            quantum += count;
            break;
        }
        }
    }
    return true;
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
    if (!checkGateModifiers(call, quantum)) return nullptr;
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

void SemanticTypeChecker::checkGateOperands(
    ast::Stmt &statement,
    ast::Stmt::Gate &call)
{
    llvm::SmallVector<ast::Expr*, 4> operands;
    std::optional<uint64_t> extent;
    for (auto*&operand : call.operands) {
        if (!operand) {
            diagnose(statement.source.Start, "missing gate operand expression");
            return;
        }
        auto before = errorCount;
        auto* type = typeExpression(operand);
        if (!type) {
            if (errorCount == before)
                diagnose(
                    operand->source.Start,
                    "gate operand has no resolved type");
            return;
        }
        if (type->kind != Kind::Qubit
            || operand->category != ast::Expr::ValueCategory::Reference) {
            diagnose(
                operand->source.Start,
                "gate operand requires a quantum reference");
            return;
        }
        if (type->width || type->element || type->shape.size() > 1
            || (!type->shape.empty()
                && (!type->shape[0] || !*type->shape[0]))) {
            diagnose(
                operand->source.Start,
                "gate operand requires a scalar qubit or a statically sized "
                "qubit register");
            return;
        }
        uint64_t count = type->shape.empty() ? 1 : *type->shape[0];
        if (!operand->reference || operand->reference->segments.empty()
            || operand->reference->extent != count
            || count > uint64_t(INT64_MAX)) {
            diagnose(
                operand->source.Start,
                "gate operand has no supported storage view");
            return;
        }
        if (!type->shape.empty()) {
            if (extent && *extent != count) {
                diagnose(
                    operand->source.Start,
                    "broadcast register operands must have equal lengths");
                return;
            }
            extent = count;
        }
        auto relation = ReferenceRelation::Disjoint;
        for (auto previous : operands) {
            auto compared = compareBroadcastOverlap(*previous, *operand);
            if (compared == ReferenceRelation::Overlapping) {
                relation = compared;
                break;
            }
            if (compared == ReferenceRelation::Unknown) relation = compared;
        }
        if (relation != ReferenceRelation::Disjoint) {
            diagnose(
                operand->source.Start,
                relation == ReferenceRelation::Overlapping
                    ? "gate operands must refer to distinct qubits"
                    : "gate operand overlap cannot be determined");
            return;
        }
        operands.push_back(operand);
    }
    call.broadcastExtent = extent;
}

void SemanticTypeChecker::visit(
    ast::Stmt &statement,
    ast::Stmt::Gate &call,
    const ast::Scope &)
{
    call.broadcastExtent.reset();
    auto* signature = checkGateSignature(statement, call);
    if (!signature) return;
    if (!checkGateParameters(statement, call, *signature)) return;
    checkGateOperands(statement, call);
}

} // namespace quantum::frontend::detail

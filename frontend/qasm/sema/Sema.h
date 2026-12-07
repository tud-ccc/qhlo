// Private implementation of QASM semantic type checking.
#ifndef QUANTUM_MLIR_FRONTEND_QASM_SEMA_SEMA_H
#define QUANTUM_MLIR_FRONTEND_QASM_SEMA_SEMA_H

#include "qasm/ast/ASTWalk.h"
#include "qasm/sema/ConstantEvaluator.h"
#include "qasm/sema/ReferenceAnalysis.h"

namespace quantum::frontend::detail {

bool integer(const ast::Type &type);
bool numeric(const ast::Type &type);
bool boolean(const ast::Type &type);
bool sameType(const ast::Type &lhs, const ast::Type &rhs);

class SemanticTypeChecker {
    ast::ASTContext &context;
    ast::CompilationUnit* unit = nullptr;
    ast::Symbol* callable = nullptr;
    bool hadError = false;
    bool sizeExpression = false;
    unsigned errorCount = 0;
    ConstantEvaluator constantEvaluator;

    enum class Conversion {
        Explicit,
        Implicit,
        Assignment,
        Promotion,
        ConstantInitializer
    };

    void diagnose(llvm::SMLoc location, const llvm::Twine &message);

    ast::Type* resolveType(
        ast::TypeSyntax &syntax,
        llvm::SMLoc location,
        bool allowVoid = false);

    ast::Type* scalar(ast::Type::Kind kind, std::optional<uint64_t> width = {});

    ast::Type* commonNumeric(ast::Type &lhs, ast::Type &rhs);

    ast::TypeSyntax syntaxFor(const ast::Type &type);

    bool canConvert(
        const ast::Type &source,
        const ast::Type &target,
        Conversion mode);

    bool
    checkConversion(ast::Expr* expression, ast::Type &target, Conversion mode);

    bool convert(ast::Expr*&expression, ast::Type &target, Conversion mode);

    bool checkConstantOperation(ast::Expr &expression, ast::Type &type);

    ast::Type* typeUnary(ast::Expr &expression, ast::Expr::Unary &node);

    ast::Type* typeBooleanBinary(ast::Expr::Binary &node);

    ast::Type* typeShift(ast::Expr &expression, ast::Expr::Binary &node);

    ast::Type* typeBitBinary(ast::Expr &expression, ast::Expr::Binary &node);

    ast::Type*
    typeNumericBinary(ast::Expr &expression, ast::Expr::Binary &node);

    ast::Type* typeBinary(ast::Expr &expression, ast::Expr::Binary &node);

    bool checkBuiltinArity(
        ast::Expr &expression,
        const ast::Expr::Call &call,
        size_t count);

    ast::Type* typeSizeof(ast::Expr &expression, ast::Expr::Call &call);

    ast::Type*
    typeComplexComponent(ast::Expr &expression, ast::Expr::Call &call);

    ast::Type* typeBitFunction(
        ast::Expr &expression,
        ast::Expr::Call &call,
        llvm::StringRef name);

    ast::Type* typeBinaryMathFunction(
        ast::Expr &expression,
        ast::Expr::Call &call,
        llvm::StringRef name);

    ast::Type* typeUnaryMathFunction(
        ast::Expr &expression,
        ast::Expr::Call &call,
        llvm::StringRef name);

    ast::Type* typeBuiltinCall(
        ast::Expr &expression,
        ast::Expr::Call &call,
        ast::Symbol &callee);

    ast::Type* typeCall(ast::Expr &expression, ast::Expr::Call &call);

    std::optional<int64_t> constantIndex(ast::Expr &expression);

    std::optional<uint64_t> selectionSize(
        ast::Expr &selector,
        uint64_t extent,
        std::vector<IndexSelection>* selections = nullptr);

    ast::Type* typeIndex(ast::Expr &expression, ast::Expr::Index &index);

    ast::Type* typeArrayInitializer(
        ast::Expr &expression,
        ast::Expr::Aggregate &aggregate,
        ast::Type* expected);

    ast::Type*
    typeConcatenation(ast::Expr &expression, ast::Expr::Aggregate &aggregate);

    ast::Type* typeInferredAggregate(ast::Expr::Aggregate &aggregate);

    ast::Type* typeAggregate(
        ast::Expr &expression,
        ast::Expr::Aggregate &aggregate,
        ast::Type* expected);

    ast::Type*
    visit(ast::Expr &expression, ast::Expr::Literal &node, ast::Type*);

    ast::Type* visit(ast::Expr &expression, ast::Expr::Name &node, ast::Type*);

    ast::Type* visit(ast::Expr &expression, ast::Expr::Unary &node, ast::Type*);

    ast::Type*
    visit(ast::Expr &expression, ast::Expr::Binary &node, ast::Type*);

    ast::Type* visit(ast::Expr &expression, ast::Expr::Call &node, ast::Type*);

    ast::Type* visit(ast::Expr &expression, ast::Expr::Cast &node, ast::Type*);

    ast::Type*
    visit(ast::Expr &expression, ast::Expr::Measure &node, ast::Type*);

    ast::Type* visit(ast::Expr &expression, ast::Expr::Index &node, ast::Type*);

    ast::Type* visit(ast::Expr &expression, ast::Expr::Range &node, ast::Type*);

    ast::Type* visit(
        ast::Expr &expression,
        ast::Expr::Aggregate &node,
        ast::Type* expected);

    ast::Type*
    typeExpression(ast::Expr*&expression, ast::Type* expected = nullptr);

    void typeSyntaxExpressions(ast::TypeSyntax &syntax);

    bool validateGateBody(ast::Stmt* statement, ast::Symbol* gate);

    bool validateGate(
        ast::Stmt &statement,
        ast::Stmt::Declaration &gate,
        const ast::Scope &scope);

    bool recordReference(ast::Expr &expression, ast::ReferenceView view);

    void typeAliasDeclaration(
        ast::Stmt &statement,
        ast::Stmt::Declaration &declaration);

    void typeVariableDeclaration(
        ast::Stmt &statement,
        ast::Stmt::Declaration &declaration,
        const ast::Scope &scope);

    bool validateSubroutine(
        ast::Stmt &statement,
        ast::Stmt::Declaration &declaration,
        const ast::Scope &scope);

    bool
    validateSubroutineBody(ast::Stmt* statement, bool returnAllowed = true);

    bool
    checkSubroutineReferences(ast::Expr &expression, ast::Expr::Call &call);

    void typeCallableDeclaration(
        ast::Stmt &statement,
        ast::Stmt::Declaration &declaration);

    void visitDeclaration(
        ast::Stmt &statement,
        ast::Stmt::Declaration &declaration,
        const ast::Scope &scope);

    bool isWritable(const ast::Expr &expression) const;

    void checkCompoundAssignment(
        ast::Stmt &statement,
        ast::Stmt::Assignment &assignment);

    void visit(
        ast::Stmt &statement,
        ast::Stmt::Assignment &assignment,
        const ast::Scope &scope);

    bool checkQuantumReference(ast::Expr*&operand, llvm::StringRef operation);

    void checkReset(ast::Stmt &statement, ast::Stmt::Action &action);

    void checkBarrier(ast::Stmt &statement, ast::Stmt::Action &action);

    void visit(
        ast::Stmt &statement,
        ast::Stmt::Action &action,
        const ast::Scope &scope);

    bool checkGateModifiers(ast::Stmt::Gate &call, size_t &quantum);

    ast::Type* checkGateSignature(ast::Stmt &statement, ast::Stmt::Gate &call);

    bool checkGateParameters(
        ast::Stmt &statement,
        ast::Stmt::Gate &call,
        const ast::Type &signature);

    void checkGateOperands(ast::Stmt &statement, ast::Stmt::Gate &call);

    void
    visit(ast::Stmt &statement, ast::Stmt::Gate &call, const ast::Scope &scope);

    bool checkForRange(
        ast::Expr &iterable,
        ast::Expr::Range &range,
        ast::Type &target);

    bool checkForIterable(ast::Expr &iterable, ast::Type &target);

    void checkFor(
        ast::Stmt &statement,
        ast::Stmt::Control &control,
        const ast::Scope &scope);

    void checkSwitch(
        ast::Stmt &statement,
        ast::Stmt::Control &control,
        const ast::Scope &scope);

    bool checkSwitchLabel(ast::Expr*&label, ast::Type* selector);

    void checkQASM2Condition(ast::Expr* condition);

    void checkQASM3Condition(ast::Expr*&condition);

    void visit(
        ast::Stmt &statement,
        ast::Stmt::Control &control,
        const ast::Scope &scope);

    void visitUnit(ast::CompilationUnit &included, const ast::Scope &scope);

    void visit(
        ast::Stmt &statement,
        ast::Stmt::Declaration &node,
        const ast::Scope &scope);

    void visit(
        ast::Stmt &statement,
        ast::Stmt::Include &node,
        const ast::Scope &scope);

    void
    visit(ast::Stmt &statement, ast::Stmt::Exit &node, const ast::Scope &scope);

    template<typename Node>
    void visit(ast::Stmt &, Node &node, const ast::Scope &scope)
    {
        ast::walkChildren(
            node,
            [&](ast::Expr*&child) {
                if (child) typeExpression(child);
            },
            [&](ast::Stmt*&child) { visitStatement(child, scope); });
    }

    void visit(
        ast::Stmt &statement,
        ast::Stmt::Block &node,
        const ast::Scope &scope);

    void visitScopedStatement(ast::Stmt* statement, const ast::Scope &scope);

    void visitStatement(ast::Stmt* statement, const ast::Scope &scope);

public:
    explicit SemanticTypeChecker(ast::ASTContext &context);

    bool run(ast::CompilationUnit &root);
};

} // namespace quantum::frontend::detail

#endif // QUANTUM_MLIR_FRONTEND_QASM_SEMA_SEMA_H

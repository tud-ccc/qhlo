/// Shared, source-owned OpenQASM syntax and semantic records.
#ifndef QUANTUM_MLIR_FRONTEND_QASM_AST_AST_H
#define QUANTUM_MLIR_FRONTEND_QASM_AST_AST_H

#include "qasm/ast/Reference.h"

#include <cassert>
#include <cstdint>
#include <llvm/ADT/StringMap.h>
#include <llvm/Support/MemoryBuffer.h>
#include <llvm/Support/SourceMgr.h>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace quantum::frontend::ast {

struct Expr;
struct Stmt;
struct Type;
struct Symbol;
struct Scope;
struct CompilationUnit;

enum class Language { QASM2, QASM3 };
enum class SymbolKind {
    Variable,
    Constant,
    Alias,
    Gate,
    Subroutine,
    Opaque,
    Extern
};
enum class Direction { None, Input, Output, InOut };

struct Type {
    static constexpr uint64_t defaultIntegerWidth = 32;
    static constexpr uint64_t defaultFloatWidth = 64;
    enum class Kind {
        Void,
        Qubit,
        Bit,
        Bool,
        Int,
        UInt,
        Float,
        Angle,
        Complex,
        Array,
        Callable
    };
    Kind kind = Kind::Void;
    std::optional<uint64_t> width;
    Type* element = nullptr;
    // Empty shape is scalar; {1} remains a one-element register/array.
    std::vector<std::optional<uint64_t>> shape;
    std::vector<Type*> parameters;
    std::vector<Direction> directions;
    Type* result = nullptr;

    uint64_t getScalarWidth() const
    {
        assert(
            (kind == Kind::Int || kind == Kind::UInt || kind == Kind::Float)
            && "expected an integer or floating-point scalar type");
        return width.value_or(
            kind == Kind::Float ? defaultFloatWidth : defaultIntegerWidth);
    }
};

/// Type spelling retains expressions until semantic resolution.
struct TypeSyntax {
    Type::Kind kind = Type::Kind::Void;
    TypeSyntax* element = nullptr;
    Expr* width = nullptr;
    std::vector<Expr*> dimensions;
    /// Array references may specify a rank instead of explicit extents.
    Expr* rank = nullptr;
    Direction direction = Direction::None;
    bool isConst = false;
};

struct Expr {
    enum class LiteralKind { Integer, Real, Imaginary, Boolean, BitString };
    enum class Operator {
        Plus,
        Minus,
        LogicalNot,
        BitNot,
        Add,
        Subtract,
        Multiply,
        Divide,
        Remainder,
        Power,
        ShiftLeft,
        ShiftRight,
        BitAnd,
        BitOr,
        BitXor,
        LogicalAnd,
        LogicalOr,
        Equal,
        NotEqual,
        Less,
        LessEqual,
        Greater,
        GreaterEqual
    };
    enum class ValueCategory { Unresolved, Value, MutableStorage, Reference };
    struct Literal {
        LiteralKind kind;
        std::string spelling;
    };
    struct Name {
        std::string spelling;
    };
    struct Unary {
        Operator op;
        Expr* operand = nullptr;
    };
    struct Binary {
        Operator op;
        Expr* lhs = nullptr;
        Expr* rhs = nullptr;
    };
    struct Call {
        Expr* callee = nullptr;
        std::vector<Expr*> arguments;
        // Quantum-call syntax separates operands from parenthesized arguments.
        std::vector<Expr*> operands;
    };
    struct Cast {
        TypeSyntax type;
        Expr* operand = nullptr;
        bool isImplicit = false;
    };
    struct Measure {
        Expr* operand = nullptr;
    };
    struct Index {
        Expr* base = nullptr;
        std::vector<Expr*> selectors;
    };
    // Missing bounds stay absent; endpoints are inclusive in source semantics.
    struct Range {
        Expr* start = nullptr;
        Expr* step = nullptr;
        Expr* stop = nullptr;
    };
    struct Aggregate {
        enum class Kind { Set, Array, Concat };
        Kind kind;
        std::vector<Expr*> elements;
    };
    using Payload = std::variant<
        Literal,
        Name,
        Unary,
        Binary,
        Call,
        Cast,
        Measure,
        Index,
        Range,
        Aggregate>;
    Expr(Payload value, llvm::SMRange source = {})
            : payload(std::move(value)),
              source(source)
    {}
    Payload payload;
    llvm::SMRange source;
    Type* type = nullptr;
    Symbol* symbol = nullptr;
    const ReferenceView* reference = nullptr;
    ValueCategory category = ValueCategory::Unresolved;
    bool isConstant = false;
};

struct Stmt {
    struct VariableDeclaration {
        SymbolKind kind = SymbolKind::Variable;
        std::string name;
        TypeSyntax type;
        Expr* initializer = nullptr;
        Symbol* symbol = nullptr;
    };
    struct AliasDeclaration {
        static constexpr SymbolKind kind = SymbolKind::Alias;
        std::string name;
        Expr* initializer = nullptr;
        Symbol* symbol = nullptr;
    };
    struct CallableDeclaration {
        // Language primitives have a semantic definition instead of a source
        // body.
        enum class Primitive { QASM2U, QASM2CX, QASM3U, QASM3GPhase };
        SymbolKind kind = SymbolKind::Gate;
        std::string name;
        TypeSyntax type;
        std::vector<Stmt*> parameters;
        Stmt* body = nullptr;
        Symbol* symbol = nullptr;
        Scope* scope = nullptr;
        std::optional<Primitive> primitive;
    };
    struct Block {
        std::vector<Stmt*> statements;
        Scope* scope = nullptr;
    };
    struct Assignment {
        Expr* target = nullptr;
        Expr* value = nullptr;
        // Absent for '='; otherwise the operation in a compound assignment.
        std::optional<Expr::Operator> compound;
        // Compound operations convert the loaded target to this type, then
        // convert the result back to the target type before storing.
        Type* compoundType = nullptr;
    };
    struct Gate {
        struct Modifier {
            enum class Kind { Control, NegativeControl, Inverse, Power };
            Kind kind;
            Expr* argument = nullptr;
            llvm::SMRange source;
        };
        Expr* callee = nullptr;
        std::vector<Expr*> parameters;
        std::vector<Expr*> operands;
        std::vector<Modifier> modifiers;
        // Absent for scalar calls; a length-one register retains extent one.
        std::optional<uint64_t> broadcastExtent;
    };
    struct Expression {
        Expr* expression = nullptr;
    };
    struct Reset {
        Expr* operand = nullptr;
    };
    struct Barrier {
        // An empty list denotes all qubits visible here (QASM3).
        std::vector<Expr*> operands;
    };
    struct If {
        Expr* condition = nullptr;
        Stmt* body = nullptr;
        Stmt* elseBody = nullptr;
    };
    struct While {
        Expr* condition = nullptr;
        Stmt* body = nullptr;
    };
    struct For {
        Stmt* variable = nullptr;
        Expr* iterable = nullptr;
        Stmt* body = nullptr;
        Scope* scope = nullptr;
    };
    struct Switch {
        struct Case {
            std::vector<Expr*> labels;
            Stmt* body = nullptr;
            // Preserve syntax so a missing case label cannot become default.
            bool isDefault = false;
        };
        Expr* selector = nullptr;
        std::vector<Case> cases;
    };
    struct Return {
        Expr* value = nullptr;
    };
    struct Break {};
    struct Continue {};
    struct End {};
    struct Include {
        std::string spelling;
        CompilationUnit* unit = nullptr;
    };
    using Payload = std::variant<
        VariableDeclaration,
        AliasDeclaration,
        CallableDeclaration,
        Block,
        Assignment,
        Gate,
        Expression,
        Reset,
        Barrier,
        If,
        While,
        For,
        Switch,
        Return,
        Break,
        Continue,
        End,
        Include>;
    Stmt(Payload value, llvm::SMRange source = {})
            : payload(std::move(value)),
              source(source)
    {}
    Payload payload;
    llvm::SMRange source;
    // Scope active on entry, before entering any scope owned by the payload.
    // This also retains the implicit scope of a single-statement body.
    Scope* enclosingScope = nullptr;
};

struct Symbol {
    std::string name;
    SymbolKind kind;
    Stmt* declaration = nullptr;
    Type* type = nullptr;
    bool isMutable = false;
    Direction direction = Direction::None;
    const ReferenceView* reference = nullptr;
    // Identifies the callable declaring a quantum parameter root.
    Symbol* parameterOf = nullptr;
};

struct Scope {
    enum class Kind { Global, Block, Gate, Subroutine };
    Scope* parent = nullptr;
    size_t parentDeclarationCount = 0;
    Kind kind = Kind::Global;
    llvm::StringMap<Symbol*> symbols;
    // Preserve declaration order for position-sensitive deferred lookup.
    std::vector<Symbol*> declarations;

    const Symbol* lookupLocal(llvm::StringRef name) const
    { return symbols.lookup(name); }

    Symbol* lookupLocal(llvm::StringRef name)
    { return const_cast<Symbol*>(std::as_const(*this).lookupLocal(name)); }

    /// Resolve at a declaration position, retaining each parent's entry cutoff.
    const Symbol* lookup(llvm::StringRef name, size_t declarationCount) const
    {
        bool restrictCapture = false;
        for (auto* scope = this; scope; scope = scope->parent) {
            assert(declarationCount <= scope->declarations.size());
            for (size_t i = declarationCount; i > 0; --i) {
                const auto* symbol = scope->declarations[i - 1];
                if (symbol->name != name) continue;
                // An inaccessible binding still hides outer declarations.
                if (restrictCapture && symbol->kind != SymbolKind::Constant
                    && symbol->kind != SymbolKind::Gate
                    && symbol->kind != SymbolKind::Opaque
                    && symbol->kind != SymbolKind::Subroutine
                    && symbol->kind != SymbolKind::Extern)
                    return nullptr;
                return symbol;
            }
            restrictCapture |=
                scope->kind == Kind::Gate || scope->kind == Kind::Subroutine;
            declarationCount = scope->parentDeclarationCount;
        }
        return nullptr;
    }

    Symbol* lookup(llvm::StringRef name, size_t declarationCount)
    {
        return const_cast<Symbol*>(
            std::as_const(*this).lookup(name, declarationCount));
    }

    const Symbol* lookup(llvm::StringRef name) const
    { return lookup(name, declarations.size()); }

    Symbol* lookup(llvm::StringRef name)
    { return lookup(name, declarations.size()); }
};

struct CompilationUnit {
    Language language;
    std::string version;
    unsigned sourceBuffer;
    std::vector<Stmt*> statements;
    Scope* scope = nullptr;
};

/// Owns every node and source buffer; links between records are non-owning.
/// Nodes and source ranges remain valid until this context is destroyed.
class ASTContext {
public:
    CompilationUnit* addUnit(
        Language language,
        std::string version,
        std::unique_ptr<llvm::MemoryBuffer> buffer,
        llvm::SMLoc includeLocation = {})
    {
        unsigned source =
            sources.AddNewSourceBuffer(std::move(buffer), includeLocation);
        units.push_back(
            std::make_unique<CompilationUnit>(
                CompilationUnit{language, std::move(version), source, {}}));
        return units.back().get();
    }

    TypeSyntax* addTypeSyntax(TypeSyntax value)
    {
        typeSyntaxes.push_back(std::make_unique<TypeSyntax>(std::move(value)));
        return typeSyntaxes.back().get();
    }

    Expr* addExpr(Expr value)
    {
        expressions.push_back(std::make_unique<Expr>(std::move(value)));
        return expressions.back().get();
    }

    Stmt* addStmt(Stmt value)
    {
        statements.push_back(std::make_unique<Stmt>(std::move(value)));
        return statements.back().get();
    }

    Type* addType(Type value)
    {
        types.push_back(std::make_unique<Type>(std::move(value)));
        return types.back().get();
    }

    const ReferenceView* addReference(ReferenceView value)
    {
        references.push_back(std::make_unique<ReferenceView>(std::move(value)));
        return references.back().get();
    }

    Symbol* addSymbol(Symbol value)
    {
        symbols.push_back(std::make_unique<Symbol>(std::move(value)));
        return symbols.back().get();
    }

    Scope* addScope(Scope value)
    {
        scopes.push_back(std::make_unique<Scope>(std::move(value)));
        return scopes.back().get();
    }

    llvm::SourceMgr sources;

private:
    std::vector<std::unique_ptr<CompilationUnit>> units;
    std::vector<std::unique_ptr<Expr>> expressions;
    std::vector<std::unique_ptr<Stmt>> statements;
    std::vector<std::unique_ptr<Type>> types;
    std::vector<std::unique_ptr<TypeSyntax>> typeSyntaxes;
    std::vector<std::unique_ptr<ReferenceView>> references;
    std::vector<std::unique_ptr<Symbol>> symbols;
    std::vector<std::unique_ptr<Scope>> scopes;
};

} // namespace quantum::frontend::ast
#endif

add_library(QuantumQASMSemanticAnalysis
    NameBinding.cpp
    ReferenceAnalysis.cpp
    TypeChecker.cpp
    SemaType.cpp
    SemaExpr.cpp
    SemaDecl.cpp
    SemaStmt.cpp
    ConstantEvaluator.cpp
)

llvm_update_compile_flags(QuantumQASMSemanticAnalysis)

target_link_libraries(QuantumQASMSemanticAnalysis
    PUBLIC
        QuantumQASMAST
    PRIVATE
        MLIRPresburger
)

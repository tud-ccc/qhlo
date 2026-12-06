add_library(QuantumQASMSemanticAnalysis
    NameBinding.cpp
    TypeChecker.cpp
    ConstantEvaluator.cpp
)

llvm_update_compile_flags(QuantumQASMSemanticAnalysis)

target_link_libraries(QuantumQASMSemanticAnalysis
    PUBLIC
        QuantumQASMAST
)

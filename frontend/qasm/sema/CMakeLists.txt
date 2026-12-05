add_library(QuantumQASMSemanticAnalysis
    QASMNameBinding.cpp
    QASMTypeChecker.cpp
    QASMConstantEvaluator.cpp
)

llvm_update_compile_flags(QuantumQASMSemanticAnalysis)

target_link_libraries(QuantumQASMSemanticAnalysis
    PUBLIC
        QuantumQASMAST
)

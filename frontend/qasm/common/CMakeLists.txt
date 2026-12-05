add_library(QuantumQASMCommon
    NativeQuantumGate.cpp
    QASMIncludeResolver.cpp
)

llvm_update_compile_flags(QuantumQASMCommon)

target_include_directories(QuantumQASMCommon
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}>
)

target_link_libraries(QuantumQASMCommon
    PUBLIC
        LLVMSupport
)

add_library(QuantumQASMSemanticAnalysis
    QASMSemanticAnalysis.cpp
    QASMConstantEvaluator.cpp
)

llvm_update_compile_flags(QuantumQASMSemanticAnalysis)

target_link_libraries(QuantumQASMSemanticAnalysis
    PRIVATE
        QuantumQASMCommon
)

add_mlir_library(QuantumQASMMLIRGen
    PARTIAL_SOURCES_INTENDED
    QASMMLIRGen.cpp

    EXCLUDE_FROM_LIBMLIR

    LINK_LIBS
    PRIVATE
        QuantumQASMCommon
        MLIRIR
        MLIRSupport
)

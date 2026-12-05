################################################################################
# qasm-quantum-frontend
#
# The QASM to quantum-mlir frontend project.
################################################################################

add_subdirectory(ast)
add_subdirectory(parsing)
add_subdirectory(sema)
add_subdirectory(codegen)
add_subdirectory(qasm2)
add_subdirectory(qasm3)

################################################################################
# QASM frontend library
################################################################################

add_mlir_library(QuantumQASMFrontend
    QASMFrontend.cpp

    EXCLUDE_FROM_LIBMLIR

    LINK_LIBS
    PRIVATE
        QuantumQASMAST
        QuantumQASMSemanticAnalysis
        QuantumQASMMLIRGen
        QuantumQASM2Frontend
        QuantumQASM3Frontend
        MLIRIR
        MLIRSupport
)

target_include_directories(QuantumQASMFrontend
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
)

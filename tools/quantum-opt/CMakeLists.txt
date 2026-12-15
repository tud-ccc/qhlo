################################################################################
# quantum-opt
#
# The quantum-mlir optimizer driver.
################################################################################

project(quantum-opt)

add_executable(${PROJECT_NAME}
    quantum-opt.cpp
)

# The registration libraries carry their upstream dependencies. Linking every
# dialect, conversion, extension, and translation again bloats the loader graph.
target_link_libraries(${PROJECT_NAME}
    PRIVATE
        MLIROptLib
        MLIRRegisterAllDialects
        MLIRRegisterAllPasses
        MLIRRegisterAllExtensions
        QuantumIR
        QuantumTransforms
        QPUIR
        QPUTransforms
        QILLRIR
        QILLRTransforms
        QuantumToQILLR
        QILLRToQuantum
        QILLRToLLVM
)

# As in upstream mlir-opt, test passes are unavailable in production builds.
if(BUILD_TESTING)
    target_compile_definitions(${PROJECT_NAME} PRIVATE QUANTUM_INCLUDE_TESTS)
    target_link_libraries(${PROJECT_NAME} PRIVATE QuantumTestPasses)
endif()

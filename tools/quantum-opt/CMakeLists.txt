################################################################################
# quantum-opt
#
# The quantum-mlir optimizer driver.
################################################################################

project(quantum-opt)

add_executable(${PROJECT_NAME}
    quantum-opt.cpp
)

# Link all standard MLIR dialect and conversion libs.
get_property(dialect_libs GLOBAL PROPERTY MLIR_DIALECT_LIBS)
get_property(conversion_libs GLOBAL PROPERTY MLIR_CONVERSION_LIBS)
get_property(extension_libs GLOBAL PROPERTY MLIR_EXTENSION_LIBS)
get_property(translation_libs GLOBAL PROPERTY MLIR_TRANSLATION_LIBS)
target_link_libraries(${PROJECT_NAME}
    PRIVATE
        MLIROptLib
        MLIRRegisterAllDialects
        MLIRRegisterAllPasses
        MLIRRegisterAllExtensions
        ${dialect_libs}
        ${conversion_libs}
        ${extension_libs}
        ${translation_libs}
)

# As in upstream mlir-opt, test passes are unavailable in production builds.
if(BUILD_TESTING)
    target_compile_definitions(${PROJECT_NAME} PRIVATE QUANTUM_INCLUDE_TESTS)
    target_link_libraries(${PROJECT_NAME} PRIVATE QuantumTestPasses)
endif()

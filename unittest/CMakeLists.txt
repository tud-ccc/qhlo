################################################################################
# quantum-mlir-tests
#
# The quantum-mlir unit test project.
################################################################################

find_package(doctest REQUIRED CONFIG)
include(doctest)

add_executable(quantum-mlir-tests
  AffinePhaseAnalysisTest.cpp
  AffinePhaseAnalysisStateTest.cpp
  AffinePhaseAnalysisStorageTest.cpp
  AffineExprTest.cpp
  GF2AffineRelationTest.cpp
  GF2BackendTest.cpp
  QuantumOpsTest.cpp
  QILLRReferenceTest.cpp
  QILLRBroadcastTest.cpp
  RegisterMappingInterfaceTest.cpp
  RegisterMappingTest.cpp
  StatePartitioningTest.cpp
  StatePromotionTest.cpp
  main.cpp
)

# MLIR-backed fixtures must match the LLVM RTTI setting.
# Keep exceptions enabled for doctest's fatal assertions.
if(NOT LLVM_ENABLE_RTTI)
  target_compile_options(quantum-mlir-tests PRIVATE ${LLVM_CXXFLAGS_RTTI_DISABLE})
endif()

target_link_libraries(quantum-mlir-tests
  PRIVATE
    doctest::doctest
    MLIRIR
    MLIRSupport
    QuantumIR
    QILLRIR
    QILLRToQuantum
    QPUIR
    QuantumAnalysis
)

doctest_discover_tests(quantum-mlir-tests)

# Run the unit suite in one process during local iteration.
add_custom_target(check-quantum-mlir-unit
  COMMAND $<TARGET_FILE:quantum-mlir-tests>
  DEPENDS quantum-mlir-tests
  USES_TERMINAL
)
add_dependencies(check-quantum-mlir-all check-quantum-mlir-unit)

if(FRONTEND_QASM)
  target_sources(quantum-mlir-tests PRIVATE
    ASTTest.cpp
    QASMFrontendTest.cpp
  )
  target_link_libraries(quantum-mlir-tests PRIVATE
    QuantumQASMAST
    QuantumQASM2Frontend
    QuantumQASM3Frontend
  )
endif()

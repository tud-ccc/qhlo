################################################################################
# quantum-mlir-tests
#
# The quantum-mlir unit test project.
################################################################################

find_package(doctest REQUIRED CONFIG)
include(doctest)

add_executable(quantum-mlir-tests
  AffinePhaseAnalysisTest.cpp
  AffinePhaseAnalysisStorageTest.cpp
  AffineExprTest.cpp
  GF2AffineRelationTest.cpp
  GF2BackendTest.cpp
  QuantumOpsTest.cpp
  RegisterRangesTest.cpp
  main.cpp
)

target_link_libraries(quantum-mlir-tests
  PRIVATE
    doctest::doctest
    MLIRIR
    MLIRSupport
    QuantumIR
    QPUIR
    QuantumAnalysis
    MLIRParser
    MLIRSCFDialect
)

target_compile_definitions(quantum-mlir-tests PRIVATE
  QUANTUM_MLIR_TEST_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../test")

doctest_discover_tests(quantum-mlir-tests)

if(FRONTEND_QASM)
  target_sources(quantum-mlir-tests PRIVATE QASMScopeTest.cpp)
  target_link_libraries(quantum-mlir-tests PRIVATE QuantumQASMCommon MLIRArithDialect)
endif()

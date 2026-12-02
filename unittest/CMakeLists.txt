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
  AffinePhaseMergeTest.cpp
  AffineExprTest.cpp
  GF2AffineRelationTest.cpp
  GF2BackendTest.cpp
  QuantumOpsTest.cpp
  RegisterMappingAnalysisTest.cpp
  RegisterMappingTest.cpp
  main.cpp
)

# Test passes derive from MLIR classes and must match their RTTI setting.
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
    QPUIR
    QuantumAnalysis
    QuantumTransforms
    MLIRPass
    MLIRParser
    MLIRFuncDialect
    MLIRControlFlowDialect
    MLIRSCFDialect
)

doctest_discover_tests(quantum-mlir-tests)

if(FRONTEND_QASM)
  target_sources(quantum-mlir-tests PRIVATE QASMScopeTest.cpp)
  target_link_libraries(quantum-mlir-tests PRIVATE QuantumQASMCommon MLIRArithDialect)
endif()

# Follow mlir/test/lib: link test passes into the optimizer only in test builds.
add_library(QuantumTestPasses STATIC
  TestRegisterMapping.cpp
  TestAffinePhase.cpp
)
if(NOT LLVM_ENABLE_RTTI)
  target_compile_options(QuantumTestPasses PRIVATE ${LLVM_CXXFLAGS_RTTI_DISABLE})
endif()
target_link_libraries(QuantumTestPasses PUBLIC
  MLIRArithDialect MLIRSCFDialect MLIRPass QuantumIR QPUIR QuantumAnalysis
  QuantumTransforms
)

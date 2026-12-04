include(AddMLIRPython)

# Specifies that all MLIR packages are co-located under the `mlir_quantum`
# top level package (the API has been embedded in a relocatable way).
add_compile_definitions("MLIR_PYTHON_PACKAGE_PREFIX=${MLIR_PYTHON_PACKAGE_PREFIX}.")

################################################################################
# Sources
################################################################################

declare_mlir_python_sources(QILLRPythonSources)

declare_mlir_dialect_python_bindings(
  ADD_TO_PARENT QILLRPythonSources
  ROOT_DIR "${CMAKE_CURRENT_SOURCE_DIR}/mlir_quantum"
  TD_FILE dialects/QILLROps.td
  SOURCES
    dialects/qillr.py
  DIALECT_NAME qillr
)

declare_mlir_python_sources(QuantumPythonSources)

declare_mlir_dialect_python_bindings(
  ADD_TO_PARENT QuantumPythonSources
  ROOT_DIR "${CMAKE_CURRENT_SOURCE_DIR}/mlir_quantum"
  TD_FILE dialects/QuantumOps.td
  SOURCES
    dialects/quantum.py
  DIALECT_NAME quantum
)

declare_mlir_python_sources(QPUPythonSources)

declare_mlir_dialect_python_bindings(
  ADD_TO_PARENT QPUPythonSources
  ROOT_DIR "${CMAKE_CURRENT_SOURCE_DIR}/mlir_quantum"
  TD_FILE dialects/QPUOps.td
  SOURCES
    dialects/qpu.py
  DIALECT_NAME qpu
)

################################################################################
# Python extensions.
# The sources for these are all in lib/Bindings/Python, but since they have to
# be rebuilt for each package and integrate with the source setup here, we
# just reference them here instead of having ordered, cross package target
# dependencies.
################################################################################

set(PYTHON_SOURCE_DIR "${CMAKE_SOURCE_DIR}/lib/Bindings/Python")

declare_mlir_python_extension(QILLRPythonSources.NanobindExtension
  MODULE_NAME _mlirDialectsQILLR
  ADD_TO_PARENT QILLRPythonSources
  ROOT_DIR "${PYTHON_SOURCE_DIR}"
  PYTHON_BINDINGS_LIBRARY nanobind
  SOURCES
    DialectQILLR.cpp
  PRIVATE_LINK_LIBS
    LLVMSupport
  EMBED_CAPI_LINK_LIBS
    MLIRCAPIIR
    MLIRCAPIQILLR
)

declare_mlir_python_extension(QuantumPythonSources.NanobindExtension
  MODULE_NAME _mlirDialectsQuantum
  ADD_TO_PARENT QuantumPythonSources
  ROOT_DIR "${PYTHON_SOURCE_DIR}"
  PYTHON_BINDINGS_LIBRARY nanobind
  SOURCES
    DialectQuantum.cpp
  PRIVATE_LINK_LIBS
    LLVMSupport
  EMBED_CAPI_LINK_LIBS
    MLIRCAPIIR
    MLIRCAPIQUANTUM
)

declare_mlir_python_extension(QPUPythonSources.NanobindExtension
  MODULE_NAME _mlirDialectsQPU
  ADD_TO_PARENT QPUPythonSources
  ROOT_DIR "${PYTHON_SOURCE_DIR}"
  PYTHON_BINDINGS_LIBRARY nanobind
  SOURCES
    DialectQPU.cpp
  PRIVATE_LINK_LIBS
    LLVMSupport
  EMBED_CAPI_LINK_LIBS
    MLIRCAPIIR
    MLIRCAPIQPU
)

################################################################################
# Common CAPI
################################################################################

add_mlir_python_common_capi_library(QILLRPythonCAPI
  INSTALL_COMPONENT QILLRPythonModules
  INSTALL_DESTINATION "${MLIR_BINDINGS_PYTHON_INSTALL_PREFIX}/_mlir_libs"
  OUTPUT_DIRECTORY "${MLIR_BINARY_DIR}/${MLIR_BINDINGS_PYTHON_INSTALL_PREFIX}/_mlir_libs"
  RELATIVE_INSTALL_ROOT "../../../.."
  DECLARED_SOURCES
    QILLRPythonSources
    MLIRPythonExtension.RegisterEverything
    MLIRPythonSources.Core
)

add_mlir_python_common_capi_library(QuantumPythonCAPI
  INSTALL_COMPONENT QuantumPythonModules
  INSTALL_DESTINATION "${MLIR_BINDINGS_PYTHON_INSTALL_PREFIX}/_mlir_libs"
  OUTPUT_DIRECTORY "${MLIR_BINARY_DIR}/${MLIR_BINDINGS_PYTHON_INSTALL_PREFIX}/_mlir_libs"
  RELATIVE_INSTALL_ROOT "../../../.."
  DECLARED_SOURCES
    QuantumPythonSources
    MLIRPythonExtension.RegisterEverything
    MLIRPythonSources.Core
)

add_mlir_python_common_capi_library(QPUPythonCAPI
  INSTALL_COMPONENT QPUPythonModules
  INSTALL_DESTINATION "${MLIR_BINDINGS_PYTHON_INSTALL_PREFIX}/_mlir_libs"
  OUTPUT_DIRECTORY "${MLIR_BINARY_DIR}/${MLIR_BINDINGS_PYTHON_INSTALL_PREFIX}/_mlir_libs"
  RELATIVE_INSTALL_ROOT "../../../.."
  DECLARED_SOURCES
    QPUPythonSources
    MLIRPythonExtension.RegisterEverything
    MLIRPythonSources.Core
)

################################################################################
# Instantiation of all Python modules
################################################################################

set(StandalonePythonModules_ROOT_PREFIX "${MLIR_BINARY_DIR}/${MLIR_BINDINGS_PYTHON_INSTALL_PREFIX}")

add_mlir_python_modules(QILLRPythonModules
  ROOT_PREFIX "${StandalonePythonModules_ROOT_PREFIX}"
  INSTALL_PREFIX "${MLIR_BINDINGS_PYTHON_INSTALL_PREFIX}"
  DECLARED_SOURCES
    QILLRPythonSources
    MLIRPythonExtension.RegisterEverything
    MLIRPythonSources
  COMMON_CAPI_LINK_LIBS
    QILLRPythonCAPI
)

add_mlir_python_modules(QuantumPythonModules
  ROOT_PREFIX "${StandalonePythonModules_ROOT_PREFIX}"
  INSTALL_PREFIX "${MLIR_BINDINGS_PYTHON_INSTALL_PREFIX}"
  DECLARED_SOURCES
    QuantumPythonSources
  COMMON_CAPI_LINK_LIBS
    QuantumPythonCAPI
)

add_mlir_python_modules(QPUPythonModules
  ROOT_PREFIX "${StandalonePythonModules_ROOT_PREFIX}"
  INSTALL_PREFIX "${MLIR_BINDINGS_PYTHON_INSTALL_PREFIX}"
  DECLARED_SOURCES
    QPUPythonSources
  COMMON_CAPI_LINK_LIBS
    QPUPythonCAPI
)

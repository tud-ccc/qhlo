set(LLVM_OPTIONAL_SOURCES QILLRToLLVM.cpp)
# Restore the original backend implementation in design prompt 10.
add_mlir_conversion_library(QILLRToLLVM
        DeferredQILLRToLLVM.cpp

    DEPENDS
        ConversionIncGen

    LINK_COMPONENTS
        Core

    LINK_LIBS PUBLIC
        QPUIR
        MLIRDialectUtils
        MLIRTransformUtils
        MLIRLLVMDialect
        QILLRIR
        MLIRIR
)

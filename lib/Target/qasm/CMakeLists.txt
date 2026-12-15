set(LLVM_OPTIONAL_SOURCES TargetQASM.cpp)
# Restore the original backend implementation in design prompt 10.
add_mlir_translation_library(QILLRToOpenQASM
    TargetQASMRegistration.cpp
    DeferredTargetQASM.cpp

    DEPENDS
    QILLRIR

    LINK_LIBS PUBLIC
        QPUIR
    MLIRIR
    QILLRIR
    )

#target_link_libraries(QIRToOpenQASM PUBLIC MLIRIR)

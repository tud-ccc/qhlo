add_mlir_dialect_library(QILLRIR
        QILLRAssembly.cpp
        QILLRAccess.cpp
        QILLRAttributes.cpp
        QILLRBase.cpp
        QILLROps.cpp
        QILLRTypes.cpp

    DEPENDS
        QILLRIncGen

    LINK_LIBS PUBLIC
        QPUIR
        QPUInterfaces
        MLIRCallInterfaces
        MLIRFunctionInterfaces
        MLIRInferTypeOpInterface
        MLIRPresburger
        MLIRIR
        QuantumIR
        MLIRParser
        MLIRViewLikeInterface
        MLIRSideEffectInterfaces
        MLIRControlFlowInterfaces
)

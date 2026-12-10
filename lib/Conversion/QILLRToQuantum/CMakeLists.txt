add_mlir_conversion_library(QILLRToQuantum
    QILLRToQuantum.cpp
    StatePromotionModels.cpp

    DEPENDS
        ConversionIncGen
        StatePromotionInterfacesIncGen

    LINK_LIBS PUBLIC
        StatePromotion
        QILLRIR
        QuantumIR
        QPUIR
        MLIRFuncDialect
        MLIRTransformUtils
)

add_mlir_library(StatePromotion
    StatePromotion.cpp
    StatePromotionInterfaces.cpp

    DEPENDS
        StatePromotionInterfacesIncGen

    LINK_LIBS PUBLIC
        MLIRIR
        MLIRTransformUtils
)

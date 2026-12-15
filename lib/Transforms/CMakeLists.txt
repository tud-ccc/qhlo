add_mlir_library(StatePromotion
    StatePartitioning.cpp
    StatePromotion.cpp
    StatePromotionInterfaces.cpp

    DEPENDS
        StatePromotionInterfacesIncGen

    LINK_LIBS PUBLIC
        MLIRIR
        MLIRTransformUtils
)

add_library(game_dino STATIC
        Dino.c
        Dino.h
        DinoAssets.h
        ../common/GameDraw.h
        ../common/GameScore.h
)
target_link_libraries(game_dino PRIVATE ch32_app_sdk)

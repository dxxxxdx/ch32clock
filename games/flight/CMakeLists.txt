add_library(game_flight STATIC
        Flight.c
        Flight.h
        FlightAssets.h
        ../common/GameDraw.h
        ../common/GameScore.h
)
target_link_libraries(game_flight PRIVATE ch32_app_sdk)

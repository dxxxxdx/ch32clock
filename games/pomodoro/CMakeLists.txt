add_library(game_pomodoro STATIC
        Pomodoro.c
        Pomodoro.h
        PomodoroData.h
        PomodoroLogo.h
        ../common/GameDraw.h
)
target_link_libraries(game_pomodoro PRIVATE ch32_app_sdk)

add_library(game_systick STATIC
        SysTick.c
        SysTick.h
        SysTickLogo.h
)
target_link_libraries(game_systick PRIVATE ch32_app_sdk)

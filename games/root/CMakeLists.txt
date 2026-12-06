add_library(app_root STATIC
        Root.c
        Root.h
        RootIcons.h
)
target_link_libraries(app_root PRIVATE ch32_app_sdk)

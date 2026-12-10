cmake_minimum_required(VERSION 3.15)

# 工具链必须在 project 前配置；本机路径明确填写，需要迁移时修改缓存参数。
set(CMAKE_SYSTEM_NAME Generic)
set(CMAKE_SYSTEM_PROCESSOR riscv)
set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)
set(TOOLCHAIN_PATH "/home/dxxdx/pub/RISC-V Embedded GCC15" CACHE PATH "WCH 工具链根目录")
set(TOOLCHAIN_PREFIX "riscv32-wch-elf" CACHE STRING "WCH 工具链前缀")

set(_toolchain_suffix "")
if(CMAKE_HOST_WIN32)
    set(_toolchain_suffix ".exe")
endif()
set(_toolchain_bin "${TOOLCHAIN_PATH}/bin/${TOOLCHAIN_PREFIX}")
set(CMAKE_C_COMPILER "${_toolchain_bin}-gcc${_toolchain_suffix}" CACHE FILEPATH "C compiler")
set(CMAKE_ASM_COMPILER "${_toolchain_bin}-gcc${_toolchain_suffix}" CACHE FILEPATH "ASM compiler")
set(CMAKE_OBJCOPY "${_toolchain_bin}-objcopy${_toolchain_suffix}" CACHE FILEPATH "objcopy")
set(CMAKE_OBJDUMP "${_toolchain_bin}-objdump${_toolchain_suffix}" CACHE FILEPATH "objdump")
set(CMAKE_SIZE "${_toolchain_bin}-size${_toolchain_suffix}" CACHE FILEPATH "size")
set(CMAKE_AR "${_toolchain_bin}-gcc-ar${_toolchain_suffix}" CACHE FILEPATH "ar")
set(CMAKE_RANLIB "${_toolchain_bin}-gcc-ranlib${_toolchain_suffix}" CACHE FILEPATH "ranlib")
foreach(_tool CMAKE_C_COMPILER CMAKE_ASM_COMPILER CMAKE_OBJCOPY CMAKE_OBJDUMP CMAKE_SIZE CMAKE_AR CMAKE_RANLIB)
    if(NOT EXISTS "${${_tool}}")
        message(FATAL_ERROR "${_tool} not found: ${${_tool}}. Set TOOLCHAIN_PATH or ${_tool}.")
    endif()
endforeach()

project(ch32clock LANGUAGES C ASM DESCRIPTION "CH32V203G6U6 clock firmware")
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Debug CACHE STRING "Build configuration" FORCE)
endif()
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(TARGET_NAME "${PROJECT_NAME}")
set(LINKER_SCRIPT "${CMAKE_CURRENT_SOURCE_DIR}/Ld/Link.ld" CACHE FILEPATH "Firmware linker script")
if(NOT EXISTS "${LINKER_SCRIPT}")
    message(FATAL_ERROR "Linker script not found: ${LINKER_SCRIPT}")
endif()

# 保留 WCH 工具链架构参数，默认 Debug 使用规范要求的 -Og。
set(ARCH_FLAGS -march=rv32imacxw -mabi=ilp32 -msmall-data-limit=8)

# OS 和应用库共用编译约定；应用仅通过公共头文件及 OSI 访问系统能力。
add_library(ch32_app_sdk INTERFACE)
target_include_directories(ch32_app_sdk INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}")
target_compile_features(ch32_app_sdk INTERFACE c_std_11)
target_compile_options(ch32_app_sdk INTERFACE
        ${ARCH_FLAGS}
        -msave-restore -fmax-errors=20 -fmessage-length=0 -fsigned-char
        -ffunction-sections -fdata-sections -fno-common
        -Wall -Wextra -Wuninitialized
        "$<$<CONFIG:Debug>:-Og;-g3>"
        $<$<COMPILE_LANGUAGE:ASM>:-x>
        $<$<COMPILE_LANGUAGE:ASM>:assembler-with-cpp>
)

add_executable(${TARGET_NAME}
        main.c
        App/Config/UserData.c
        Component/oled/digit_font.c
        BSP/systemInit.c
        BSP/GPIO.c
        BSP/clocktick.c
        BSP/AppGuard.c
        BSP/AppGuard.S
        BSP/AppGuard.h
        BSP/TIM.c
        BSP/Flash.c
        BSP/I2C.c
        BSP/IRQ.c
        Component/oled/oled.c
        Component/oled/oled_ch32.c
        Component/EC11/EC11.c
        Component/EC11/EC11_ch32.c
        Component/buzzer/buzzer.c
        Component/buzzer/BuzzerTone.h
        Component/buzzer/buzzer_ch32.c
        bootLoader/bootCfg.c
        Startup/startup_ch32v20x_D6.S
        User/system_ch32v20x.c
        DEBUG/PeripheralTest.c
        DEBUG/PeripheralTest.h
        Component/InternalFlash/InternalFlash.c
        Component/InternalFlash/InternalFlash.h
        Component/InternalFlash/InternalFlash_ch32.c
        Component/InternalFlash/InternalFlash_ch32.h
        App/Config/UserData.h
        App/Config/SystemSettings.h
        App/Config/FlashTypes.h
        App/APPManager.c
        App/APPManager.h
        App/app.c
        App/app.h
        App/Logo.h
        App/OSInterface.c
        App/OSInterface.h
        BSP/random.c
        BSP/random.h
)

add_subdirectory(games)
target_link_libraries(${TARGET_NAME} PRIVATE ch32_app_sdk app_root game_pomodoro game_dino game_flight game_systick)

# Debug 默认固定为六字节全零，避免重新编译后上电清理调试配置；需要时显式启用时间戳。
option(PRESET_CONFIG_DEBUG_TIMESTAMP "Debug 配置版本使用构建时间戳" OFF)
set(PRESET_VERSION_HEADER "${CMAKE_CURRENT_BINARY_DIR}/generated/PresetBuildVersion.h")
add_custom_target(preset_build_version
        COMMAND "${CMAKE_COMMAND}" "-DOUTPUT_FILE=${PRESET_VERSION_HEADER}"
            "-DBUILD_CONFIG=$<CONFIG>"
            "-DDEBUG_TIMESTAMP=${PRESET_CONFIG_DEBUG_TIMESTAMP}"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/GeneratePresetBuildVersion.cmake"
        BYPRODUCTS "${PRESET_VERSION_HEADER}"
        COMMENT "生成配置版本宏（Debug 默认固定为全零）"
        VERBATIM
)
add_dependencies(${TARGET_NAME} preset_build_version)
target_compile_options(${TARGET_NAME} PRIVATE
        "$<$<COMPILE_LANGUAGE:C>:-include>"
        "$<$<COMPILE_LANGUAGE:C>:${PRESET_VERSION_HEADER}>"
)

# 运行期 BSP 直接操作厂家寄存器宏；仅保留强关联启动的厂家系统时钟实现。
target_include_directories(${TARGET_NAME} PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}"
        "${CMAKE_CURRENT_SOURCE_DIR}/BSP"
        "${CMAKE_CURRENT_SOURCE_DIR}/Peripheral/inc"
        "${CMAKE_CURRENT_SOURCE_DIR}/Core"
        "${CMAKE_CURRENT_SOURCE_DIR}/User"
)
target_compile_definitions(${TARGET_NAME} PRIVATE CH32V20x_D6)
target_link_options(${TARGET_NAME} PRIVATE
        ${ARCH_FLAGS}
        -msave-restore "-T${LINKER_SCRIPT}" -nostartfiles
        -Wl,--gc-sections "-Wl,-Map,${CMAKE_CURRENT_BINARY_DIR}/${TARGET_NAME}.map"
        --specs=nano.specs --specs=nosys.specs -Wl,--print-memory-usage
        # 配置读取尚未接入时，也必须将版本常量保留在固件 Flash 中。
        -Wl,--undefined=UserDataVersion
)
set_property(TARGET ${TARGET_NAME} APPEND PROPERTY LINK_DEPENDS "${LINKER_SCRIPT}")

# 每次链接后生成可烧录文件和反汇编，显示 Flash/RAM 用量；不执行烧录。
add_custom_command(TARGET ${TARGET_NAME} POST_BUILD
        COMMAND "${CMAKE_OBJCOPY}" -O ihex "$<TARGET_FILE:${TARGET_NAME}>" "${TARGET_NAME}.hex"
        COMMAND "${CMAKE_COMMAND}"
            "-DOBJDUMP=${CMAKE_OBJDUMP}"
            "-DELF_FILE=$<TARGET_FILE:${TARGET_NAME}>"
            "-DOUTPUT_PREFIX=${CMAKE_CURRENT_BINARY_DIR}/${TARGET_NAME}"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/GenerateDisassembly.cmake"
        COMMAND "${CMAKE_SIZE}" "$<TARGET_FILE:${TARGET_NAME}>"
        COMMAND "${CMAKE_COMMAND}" -E copy "$<TARGET_FILE:${TARGET_NAME}>"
            "${CMAKE_CURRENT_SOURCE_DIR}/${TARGET_NAME}.elf"
        WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}"
        COMMENT "生成 HEX、反汇编并输出 Flash/RAM 用量"
        VERBATIM
)
# 优先使用本机 /bin/eanaly，CSV 由工具输出到当前构建目录的 elf_layout_output。
find_program(EANALY_EXE NAMES eanaly HINTS /bin "${TOOLCHAIN_PATH}/bin")
if(EANALY_EXE)
    add_custom_command(TARGET ${TARGET_NAME} POST_BUILD
            COMMAND "${EANALY_EXE}" "$<TARGET_FILE:${TARGET_NAME}>"
            WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}"
            COMMENT "输出 ELF 符号表 CSV"
            VERBATIM
    )
endif()

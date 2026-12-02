#include "Preferences.h"

/* 常量仅在此定义，业务和平台绑定共同引用，不在多个头文件使用者中重复生成。 */
const uint8_t PreferencesVersion[CONFIG_VERSION_BYTES]
    __attribute__((section(".rodata.PreferencesVersion"))) = {
        (uint8_t)(PRESET_CONFIG_BUILD_VERSION >> 40U),
        (uint8_t)(PRESET_CONFIG_BUILD_VERSION >> 32U),
        (uint8_t)(PRESET_CONFIG_BUILD_VERSION >> 24U),
        (uint8_t)(PRESET_CONFIG_BUILD_VERSION >> 16U),
        (uint8_t)(PRESET_CONFIG_BUILD_VERSION >> 8U),
        (uint8_t)PRESET_CONFIG_BUILD_VERSION,
    };

const Preferences DefaultPreferences = {
    .display = {.brightness = 3},
    .sound = {.volume = 2, .muted = 0},
    .presets = {
        .items = {{25, 5}, {50, 10}, {15, 3}},
        .count = 2,
    },
};

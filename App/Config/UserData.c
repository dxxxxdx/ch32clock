#include "UserData.h"

/* 常量仅在此定义，业务和平台绑定共同引用，不在多个头文件使用者中重复生成。 */
const uint8_t UserDataVersion[CONFIG_VERSION_BYTES]
    __attribute__((section(".rodata.UserDataVersion"))) = {
        (uint8_t)(PRESET_CONFIG_BUILD_VERSION >> 40U),
        (uint8_t)(PRESET_CONFIG_BUILD_VERSION >> 32U),
        (uint8_t)(PRESET_CONFIG_BUILD_VERSION >> 24U),
        (uint8_t)(PRESET_CONFIG_BUILD_VERSION >> 16U),
        (uint8_t)(PRESET_CONFIG_BUILD_VERSION >> 8U),
        (uint8_t)PRESET_CONFIG_BUILD_VERSION,
    };

/* 空用户数据不替应用决定默认值，各应用负责解释及初始化自己的槽位。 */
const UserData DefaultUserData = {0};

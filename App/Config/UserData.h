#ifndef CH32CLOCK_USER_DATA_H
#define CH32CLOCK_USER_DATA_H

#include <stdint.h>
#include <stddef.h>
#include "FlashTypes.h"

enum {
    APP_DATA_BYTES = 16,
    USER_DATA_APP_COUNT = 10,
    USER_DATA_BYTES = APP_DATA_BYTES * USER_DATA_APP_COUNT,
};

enum { POMODORO_PRESET_CAPACITY = 3 };

/* 业务层与存储组件共用的数据约定，仅定义配置布局，不引用设备或业务实例。 */
typedef struct {
    uint8_t focusMinutes; // 专注时长，编辑业务限制为 1～99 分钟。
    uint8_t breakMinutes; // 休息时长，编辑业务限制为 1～99 分钟。
} Preset;

typedef struct {
    uint8_t brightness; // 显示亮度档位，配置业务限制为 1～5。
} DisplayConfig;

typedef struct {
    uint8_t volume; // 提示音音量档位，配置业务限制为 1～5。
    uint8_t muted; // 静音标志位，仅由配置业务维护。
} SoundConfig;

typedef struct {
    Preset items[POMODORO_PRESET_CAPACITY]; // 本配置持有的全部预设，隐藏项仍保留参数。
    uint8_t count; // 可见预设数，配置业务限制为 1～POMODORO_PRESET_CAPACITY。
} PresetConfig;

/* 每个应用独占一个槽位，槽内布局由对应应用自行解释。 */
typedef struct {
    uint8_t data[APP_DATA_BYTES]; // 本应用持有的 16 字节用户数据。
} AppData;

/* ConfigManager 整块读写，APPManager 按应用注册序号分发单个槽位。 */
typedef struct {
    AppData appData[USER_DATA_APP_COUNT]; // 本记录持有的 10 个应用槽位，已分配的序号必须保持稳定。
} UserData;

_Static_assert(sizeof(AppData) == 16U, "AppData must occupy 16 bytes");
_Static_assert(sizeof(UserData) == 160U, "UserData must occupy 160 bytes");

/* 用户数据页持有完整的 256B 存储记录；保留区写入前必须清零。
 * 版本保存构建时间的 6 个 BCD 字节，CRC32 覆盖页内前 252B。 */
typedef struct {
    uint32_t magic; // 偏移 0～3：固定标识，用于识别配置记录。
    uint8_t version[6]; // 偏移 4～9：按年、月、日、时、分、秒顺序保存构建版本。
    uint8_t versionPadding[2]; // 偏移 10～11：显式对齐序号，统一写入 0。
    uint32_t sequence; // 偏移 12～15：保存序号，用于选择最新有效记录。

    UserData userData; // 偏移 16～175：本记录持有的全部 10 个应用槽位。
    uint8_t reserved[76]; // 偏移 176～251：保留字节，统一写入 0。

    uint32_t crc32; // 偏移 252～255：页内前 252B 的 CRC32 校验值。
} UserDataPage;

_Static_assert(sizeof(UserDataPage) == 256U, "UserDataPage must occupy 256 bytes");
_Static_assert(_Alignof(UserDataPage) == 4U, "UserDataPage must be word aligned");
_Static_assert(offsetof(UserDataPage, magic) == 0U, "magic offset must be 0");
_Static_assert(offsetof(UserDataPage, version) == 4U, "version offset must be 4");
_Static_assert(sizeof(((UserDataPage *)0)->version) == 6U, "version must occupy 6 bytes");
_Static_assert(offsetof(UserDataPage, versionPadding) == 10U, "versionPadding offset must be 10");
_Static_assert(offsetof(UserDataPage, sequence) == 12U, "sequence offset must be 12");
_Static_assert(offsetof(UserDataPage, userData) == 16U, "userData offset must be 16");
_Static_assert(offsetof(UserDataPage, reserved) == 176U, "reserved offset must be 176");
_Static_assert(offsetof(UserDataPage, crc32) == 252U, "crc32 offset must be 252");

/* CMake 的 Debug 默认传入 0x000000000000ULL；启用时间戳时形如 0x261202222440ULL。
 * 常量仅保存六字节，分别为全零或 26 12 02 22 24 40。
 * 显式放入 .rodata，避免小常量进入链接到 RAM 的 .srodata。
 * 上电加载配置时，应当将页内 version 与本常量的全部六字节比较。 */
extern const uint8_t UserDataVersion[CONFIG_VERSION_BYTES];
extern const UserData DefaultUserData;

#endif

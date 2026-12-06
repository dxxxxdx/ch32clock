#ifndef CH32CLOCK_SYSTEM_SETTINGS_H
#define CH32CLOCK_SYSTEM_SETTINGS_H

#include "UserData.h"

/* 小端为 ROT1，区分 Root 系统设置与原先 0 号 SysTick demo 的存档。 */
#define ROOT_APP_DATA_MAGIC UINT32_C(0x31544F52)

/* 当前生效值由 APPManager 常驻持有，Root 仅持有编辑期间的副本。 */
typedef struct {
    uint8_t volume; // 默认音量，范围 0～5，零表示静音。
    uint8_t contrast; // 默认 OLED 对比度，范围 0～255。
} SystemSettings;

/* Root 独占 0 号 AppData，APPManager 在启动及保存成功后解析本布局。 */
typedef struct {
    uint32_t magic; // 存档格式标识，固定为 ROOT_APP_DATA_MAGIC。
    SystemSettings settings; // 本记录持有的系统默认音量和对比度。
    uint8_t reserved[10]; // 本格式保留字节，保存时统一清零。
} RootAppData;

_Static_assert(sizeof(SystemSettings) == 2U, "System settings must occupy two bytes");
_Static_assert(sizeof(RootAppData) == sizeof(AppData), "Root record must occupy one AppData slot");
_Static_assert(offsetof(RootAppData, settings) == 4U, "Root settings must follow the format tag");

#endif //CH32CLOCK_SYSTEM_SETTINGS_H

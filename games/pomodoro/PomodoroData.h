#ifndef CH32CLOCK_POMODORO_DATA_H
#define CH32CLOCK_POMODORO_DATA_H

#include "App/Config/UserData.h"

enum { POMODORO_PRESET_CAPACITY = 3U };
#define POMODORO_DATA_MAGIC UINT32_C(0x314D4F50) // 小端存储为 POM1，表示当前预设存档格式。

typedef struct {
    uint8_t focusMinutes; // 专注时长，编辑和加载业务均限制为 1～99 分钟。
    uint8_t breakMinutes; // 休息时长，编辑和加载业务均限制为 1～99 分钟。
} Preset;

typedef struct {
    Preset items[POMODORO_PRESET_CAPACITY]; // 本配置持有三组预设，隐藏项也保留时长。
    uint8_t count; // 可见预设数，编辑和加载业务均限制为 1～3。
} PresetConfig;

/* 本格式只属于番茄钟，系统默认音量、对比度由 APPManager 的常驻配置提供。 */
typedef struct {
    uint32_t magic; // 偏移 0～3：本应用的存档格式标识。
    PresetConfig presets; // 偏移 4～10：三组专注/休息分钟数及可见数量。
    uint8_t reserved[5]; // 偏移 11～15：保留字节，保存时统一清零。
} PomodoroRecord;

_Static_assert(sizeof(PomodoroRecord) == sizeof(AppData), "Pomodoro record must occupy one AppData slot");
_Static_assert(offsetof(PomodoroRecord, presets) == 4U, "Presets must begin at byte four");
_Static_assert(offsetof(PomodoroRecord, reserved) == 11U, "Reserved bytes must begin at byte eleven");

#endif //CH32CLOCK_POMODORO_DATA_H

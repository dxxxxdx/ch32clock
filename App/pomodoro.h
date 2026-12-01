#ifndef POMODORO_H
#define POMODORO_H

#include <stdint.h>
#include "Component/EC11/EC11.h"
#include "Component/buzzer/buzzer.h"
#include "Component/oled/oled.h"

enum {
    POMODORO_PRESET_CAPACITY = 3,
    POMODORO_TICKS_PER_SECOND = 200,
    POMODORO_TICKS_PER_MINUTE = 60 * POMODORO_TICKS_PER_SECOND,
};

typedef uint8_t Page;
enum { HOME, PREVIEW, EDIT_PRESET, TIMER, SETTINGS, EDIT_SETTING };
typedef uint8_t Setting;
enum { BRIGHTNESS, VOLUME, MUTE, PRESET_COUNT, SETTING_COUNT };
typedef uint8_t Gesture;
enum { NO_CLICK, CLICK, BACK };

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

typedef struct {
    DisplayConfig display; // 本配置持有的显示参数。
    SoundConfig sound; // 本配置持有的声音参数。
    PresetConfig presets; // 本配置持有的计时预设。
} Preferences;

typedef struct {
    uint8_t value; // 设置编辑暂存值，确认后才写入用户配置。
    uint8_t editingBreak; // 预设编辑目标标志位，1 表示休息时长。
} EditorState;

typedef struct {
    Page page; // 当前页面，仅由导航业务维护。
    uint8_t selectedPreset; // 当前预设索引，等于可见预设数时表示设置入口。
    Setting selectedSetting; // 当前设置项索引，仅由导航业务更新。
    EditorState editor; // 本状态持有的编辑暂存区。
} NavigationState;

typedef struct {
    uint32_t remainingTicks; // 当前阶段的剩余 5 ms 节拍数，仅由计时业务更新。
    uint8_t inBreak; // 休息阶段标志位，仅由计时业务维护。
    uint8_t paused; // 暂停标志位，由按键业务维护。
} CountdownState;

typedef struct {
    uint8_t raw; // 最近一次采样的按下状态，仅由手势识别更新。
    uint8_t stable; // 消抖后的按下状态，仅由手势识别维护。
    uint8_t pending; // 等待第二次单击的标志位，仅由手势识别维护。
    uint8_t consumed; // 本次按下已生成手势的标志位，避免长按重复上报。
    uint32_t changedAt; // 原始电平最近变化时的 5 ms 节拍。
    uint32_t pressedAt; // 消抖确认按下时的 5 ms 节拍。
    uint32_t releasedAt; // 待确认单击释放时的 5 ms 节拍。
} Button;

/* 设备和时基仅仅被引用，必须在应用整个运行期间保持有效。 */
typedef struct {
    OLED *const display; // 引用外部显示组件，初始化后不再替换。
    EC11 *const encoder; // 引用外部编码器组件，初始化后不再替换。
    Buzzer *const buzzer; // 引用外部蜂鸣器组件，初始化后不再替换。
    const volatile uint32_t *const tick5ms; // 引用中断更新的 5 ms 时基。
} PomodoroDevices;

typedef struct {
    uint32_t startedAt; // 到时提示开始时的 5 ms 节拍。
    uint8_t visible; // 提示可见标志位，由服务超时及用户输入维护。
} NoticeState;

typedef struct {
    uint32_t lastTick; // 上一次业务处理时的 5 ms 节拍，用于计算经过时间。
    NoticeState notice; // 本服务持有的到时提示状态。
} ServiceState;

typedef struct {
    char line[22]; // 本应用持有的单行文本暂存区，仅由主循环绘图更新。
} DisplayState;

/* 应用持有配置和全部业务状态，周期服务负责推进设备、计时、输入和绘图。 */
typedef struct {
    PomodoroDevices devices; // 本应用持有的设备引用表。
    Preferences prefs; // 本应用持有的用户配置，仅由配置业务更新。
    NavigationState navigation; // 本应用持有的导航和编辑状态。
    CountdownState countdown; // 本应用持有的倒计时状态。
    Button button; // 本应用持有的按键消抖和手势状态。
    ServiceState service; // 本应用持有的周期服务状态。
    DisplayState display; // 本应用持有的绘图暂存区。
} Pomodoro;

extern const Preferences DefaultPreferences;
extern Pomodoro g_Pomodoro;

/* 以下业务接口仅在主循环调用，app 和配置必须有效；索引由导航业务保证。 */
void Pomodoro_Turn(Pomodoro *app, int steps);
void Pomodoro_Press(Pomodoro *app, Gesture gesture);
/* 阶段结束时返回 1，供服务层安排提示。 */
uint8_t Pomodoro_AdvanceTimer(Pomodoro *app, uint32_t elapsed);
uint32_t Pomodoro_SecondsRemaining(const Pomodoro *app);
Gesture Pomodoro_SampleButton(Button *button, uint8_t down, uint32_t now);
uint8_t Pomodoro_GetSetting(const Preferences *prefs, Setting setting);

/* 外设和 OLED 初始化后调用；Service 必须在 Init 之后反复调用。 */
void Pomodoro_Init(Pomodoro *app);
void Pomodoro_Service(Pomodoro *app);

#endif

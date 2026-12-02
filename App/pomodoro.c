#include "pomodoro.h"

enum { PRESET_MIN_MINUTES = 1, PRESET_MAX_MINUTES = 99 };

static const struct {
    uint8_t minimum; // 设置编辑允许的最小值，由编译期配置决定。
    uint8_t maximum; // 设置编辑允许的最大值，由编译期配置决定。
} SettingLimits[SETTING_COUNT] = {
    [BRIGHTNESS] = {1, 5},
    [VOLUME] = {1, 5},
    [MUTE] = {0, 1},
    [PRESET_COUNT] = {1, POMODORO_PRESET_CAPACITY},
};

uint8_t Pomodoro_GetSetting(const Preferences *const prefs, Setting setting)
{
    switch (setting) {
    case BRIGHTNESS: return prefs->display.brightness;
    case VOLUME: return prefs->sound.volume;
    case MUTE: return prefs->sound.muted;
    case PRESET_COUNT: return prefs->presets.count;
    default: return 0;
    }
}

// ============================================================================
// 配置业务校验，负责将 Flash 返回的外部数据限制在编辑业务允许的范围内。
// ============================================================================
// 1. 共用设置项范围检查显示和声音参数、可见预设数；2. 检查全部预设，包括隐藏项。
uint8_t Pomodoro_ValidatePreferences(const Preferences *const prefs)
{
    // 1. 读取后先验证，再允许业务使用配置索引、亮度档位和声音参数。
    for (Setting setting = 0U; setting < SETTING_COUNT; ++setting) {
        uint8_t value = Pomodoro_GetSetting(prefs, setting);
        if (value < SettingLimits[setting].minimum || value > SettingLimits[setting].maximum)
            return 0U;
    }
    // 2. 隐藏预设以后可能重新显示，其参数也必须保持合法。
    for (uint8_t index = 0U; index < POMODORO_PRESET_CAPACITY; ++index) {
        const Preset *preset = &prefs->presets.items[index];
        if (preset->focusMinutes < PRESET_MIN_MINUTES || preset->focusMinutes > PRESET_MAX_MINUTES ||
            preset->breakMinutes < PRESET_MIN_MINUTES || preset->breakMinutes > PRESET_MAX_MINUTES)
            return 0U;
    }
    return 1U;
}

static void setSetting(Preferences *const prefs, Setting setting, uint8_t value)
{
    switch (setting) {
    case BRIGHTNESS: prefs->display.brightness = value; break;
    case VOLUME: prefs->sound.volume = value; break;
    case MUTE: prefs->sound.muted = value; break;
    case PRESET_COUNT: prefs->presets.count = value; break;
    default: break;
    }
}

static uint8_t clamp(int value, int low, int high)
{
    if (value < low) return low;
    if (value > high) return high;
    return value;
}

static uint8_t cycle(int index, int steps, int count)
{
    return ((index + steps) % count + count) % count;
}

// ============================================================================
// 旋转业务，负责切换选中项或修改当前编辑值。
// ============================================================================
// 首页和设置页循环选择；预设与设置编辑页按各自有效范围限制数值。
void Pomodoro_Turn(Pomodoro *const app, int steps)
{
    NavigationState *const nav = &app->navigation;
    switch (nav->page) {
    case HOME:
        nav->selectedPreset = cycle(nav->selectedPreset, steps, app->prefs.presets.count + 1);
        break;
    case EDIT_PRESET: {
        Preset *p = &app->prefs.presets.items[nav->selectedPreset];
        uint8_t *minutes = nav->editor.editingBreak ? &p->breakMinutes : &p->focusMinutes;
        *minutes = clamp(*minutes + steps, PRESET_MIN_MINUTES, PRESET_MAX_MINUTES);
        break;
    }
    case SETTINGS:
        nav->selectedSetting = cycle(nav->selectedSetting, steps, SETTING_COUNT);
        break;
    case EDIT_SETTING:
        nav->editor.value = clamp(nav->editor.value + steps,
                                  SettingLimits[nav->selectedSetting].minimum,
                                  SettingLimits[nav->selectedSetting].maximum);
        break;
    default: break;
    }
}

// ============================================================================
// 按键业务，负责根据页面分发确认或返回操作。
// ============================================================================
// 先排除空手势，再更新导航、编辑或计时状态；末端业务直接使用 switch。
void Pomodoro_Press(Pomodoro *const app, Gesture gesture)
{
    NavigationState *const nav = &app->navigation;
    CountdownState *const timer = &app->countdown;
    if (gesture == NO_CLICK) return;
    uint8_t back = gesture == BACK;
    switch (nav->page) {
    case HOME:
        if (nav->selectedPreset == app->prefs.presets.count) {
            if (!back) {
                nav->page = SETTINGS;
                nav->selectedSetting = BRIGHTNESS;
            }
        } else {
            nav->editor.editingBreak = 0;
            nav->page = back ? EDIT_PRESET : PREVIEW;
        }
        break;
    case PREVIEW:
        if (back) nav->page = HOME;
        else {
            nav->page = TIMER;
            timer->inBreak = timer->paused = 0;
            timer->remainingTicks = app->prefs.presets.items[nav->selectedPreset].focusMinutes *
                                    POMODORO_TICKS_PER_MINUTE;
        }
        break;
    case TIMER:
        if (back) nav->page = PREVIEW;
        else timer->paused = !timer->paused;
        break;
    case EDIT_PRESET:
        if (back) {
            nav->page = HOME;
            break;
        }
        nav->editor.editingBreak = !nav->editor.editingBreak;
        break;
    case SETTINGS:
        if (back) nav->page = HOME;
        else {
            nav->editor.value = Pomodoro_GetSetting(&app->prefs, nav->selectedSetting);
            nav->page = EDIT_SETTING;
        }
        break;
    case EDIT_SETTING:
        nav->page = SETTINGS;
        if (!back) {
            setSetting(&app->prefs, nav->selectedSetting, nav->editor.value);
            nav->selectedPreset = app->prefs.presets.count; /* 预设数改变后，仍选中设置入口。 */
        }
        break;
    }
}

// ============================================================================
// 倒计时业务，负责扣除经过时间并处理专注、休息和预览之间的阶段切换。
// ============================================================================
// 暂停或离开计时页时不推进；跨专注边界的超出节拍继续计入休息阶段。
uint8_t Pomodoro_AdvanceTimer(Pomodoro *const app, uint32_t elapsed)
{
    CountdownState *const timer = &app->countdown;
    if (app->navigation.page != TIMER || timer->paused) return 0;
    if (elapsed < timer->remainingTicks) {
        timer->remainingTicks -= elapsed;
        return 0;
    }
    // 专注结束后剩余的经过时间来自本次节拍差，必须继续抵扣休息时长。
    elapsed -= timer->remainingTicks;
    // 休息节拍由当前预设分钟数换算，预设编辑保证分钟数为 1～99。
    uint32_t breakTicks = app->prefs.presets.items[app->navigation.selectedPreset].breakMinutes *
                          POMODORO_TICKS_PER_MINUTE;
    if (!timer->inBreak && elapsed < breakTicks) {
        timer->inBreak = 1;
        timer->remainingTicks = breakTicks - elapsed;
    } else {
        app->navigation.page = PREVIEW;
        timer->remainingTicks = 0;
    }
    return 1;
}

// ============================================================================
// 按键手势识别，负责消抖并将单击、双击和长按转为业务手势。
// ============================================================================
// 1. 记录原始电平；2. 消抖后维护按下/释放状态；3. 判定长按或等待单击窗口结束。
Gesture Pomodoro_SampleButton(Button *button, uint8_t down, uint32_t now)
{
    down = down != 0U;
    enum { DEBOUNCE = 4, DOUBLE = 60, HOLD = 140 }; /* 20、300、700 ms，均换算为 5 ms 节拍。 */
    // 1. 电平变化只记录时间，必须稳定满消抖时长才更新有效状态。
    if (down != button->raw) {
        button->raw = down;
        button->changedAt = now;
    }
    // 2. 有效按下开始计时，释放后维护单击等待标志位或生成双击返回。
    if (button->raw != button->stable && now - button->changedAt >= DEBOUNCE) {
        button->stable = down;
        if (down) {
            button->pressedAt = now;
            button->consumed = 0;
        } else if (!button->consumed) {
            if (button->pending) {
                button->pending = 0;
                return BACK;
            }
            button->pending = 1;
            button->releasedAt = now;
        }
    }
    // 3. 长按仅消费一次；单击必须等待双击窗口且当前没有按下。
    if (button->stable && !button->consumed && now - button->pressedAt >= HOLD) {
        button->consumed = 1;
        button->pending = 0;
        return BACK;
    }
    if (button->pending && !button->stable && !button->raw && now - button->releasedAt >= DOUBLE) {
        button->pending = 0;
        return CLICK;
    }
    return NO_CLICK;
}

/* 绘图和服务共用同一向上取整规则，避免两个调用者各自维护换算。 */
uint32_t Pomodoro_SecondsRemaining(const Pomodoro *const app)
{
    return (app->countdown.remainingTicks + POMODORO_TICKS_PER_SECOND - 1U) /
           POMODORO_TICKS_PER_SECOND;
}

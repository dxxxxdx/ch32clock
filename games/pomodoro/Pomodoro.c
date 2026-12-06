#include "Pomodoro.h"
#include "PomodoroData.h"
#include "PomodoroLogo.h"
#include "games/common/GameDraw.h"
#include "Component/oled/digit_font.h"
#include <string.h>

enum {
    TICKS_PER_SECOND = 200U,
    TICKS_PER_MINUTE = TICKS_PER_SECOND * 60U,
    ALERT_DURATION_TICKS = 120U,
    NOTICE_DURATION_TICKS = 400U,
    MIN_MINUTES = 1U,
    MAX_MINUTES = 99U,
};

typedef uint8_t Page;
enum { PAGE_HOME, PAGE_PREVIEW, PAGE_EDIT_PRESET, PAGE_TIMER, PAGE_EDIT_COUNT };
typedef uint32_t PomodoroWord __attribute__((may_alias));

/* 仅预设需要存档；计时、页面和编辑标志均由 tp 引用共享 App RAM。 */
typedef struct {
    PresetConfig presets; // 本应用持有的三组预设，加载后由编辑回调更新。
    uint32_t remainingTicks; // 当前阶段剩余的 5ms 节拍数，暂停时保持不变。
    uint32_t lastTick5ms; // 最近一次推进业务的系统节拍，输入回调和 service 共用。
    uint32_t noticeStartedAt; // 到时提示开始的系统节拍，用于按无符号差值判定超时。
    Page page; // 当前页面，仅由导航和阶段完成业务维护。
    uint8_t selectedPreset; // 当前预设序号；等于 count 时表示预设数量入口。
    uint8_t editingBreak; // 编辑目标标志位，零为专注，一为休息。
    uint8_t inBreak; // 当前阶段为休息的标志位，专注结束后置一。
    uint8_t paused; // 计时暂停标志位，由单击回调切换。
    uint8_t noticeVisible; // 到时提示可见标志位，由阶段切换、超时和输入维护。
    uint8_t presetsDirty; // 预设已修改但尚未保存成功的标志位。
    uint8_t saveFailed; // 最近一次预设保存未成功的标志位，供编辑页面提示。
    uint8_t dirty; // 需要重绘的标志位，提交画面成功后清零。
} PomodoroState;

_Static_assert(sizeof(PomodoroState) % 4U == 0U, "Pomodoro RAM must be word aligned");
_Static_assert(sizeof(PomodoroState) <= 128U, "Pomodoro state must fit in 128 bytes");

/* 默认值常驻 Flash；未使用的第三组仍保留，改变可见数量不会覆盖它。 */
static const PresetConfig DefaultPresets __attribute__((section(".rodata.PomodoroDefaults"))) = {
    .items = {{25U, 5U}, {50U, 10U}, {15U, 3U}},
    .count = 2U,
};

// ============================================================================
// 存档校验，负责检查格式、可见数量及全部预设，隐藏项也必须满足分钟数范围。
// ============================================================================
static uint8_t validRecord(const PomodoroRecord *record)
{
    if (record->magic != POMODORO_DATA_MAGIC || record->presets.count == 0U ||
        record->presets.count > POMODORO_PRESET_CAPACITY) return 0U;
    for (uint8_t index = 0U; index < POMODORO_PRESET_CAPACITY; ++index) {
        const Preset *preset = &record->presets.items[index];
        if (preset->focusMinutes < MIN_MINUTES || preset->focusMinutes > MAX_MINUTES ||
            preset->breakMinutes < MIN_MINUTES || preset->breakMinutes > MAX_MINUTES) return 0U;
    }
    return 1U;
}

// ============================================================================
// 预设加载，负责读取本应用槽位，无记录、格式错误或读取失败时保留出厂默认预设。
// ============================================================================
// 仅在进入应用时调用，不主动写默认值；其他应用数据不进入本应用运行区。
static void loadPresets(PomodoroState *self)
{
    self->presets = DefaultPresets;
    AppData data;
    if (OSI.loadAppData(&data) != OS_ACCEPT) return;
    PomodoroRecord record;
    memcpy(&record, data.data, sizeof(record));
    if (validRecord(&record) != 0U) self->presets = record.presets;
}

// ============================================================================
// 预设保存，负责将三组时长和可见数量打包为本应用的 16B 存档，再同步提交。
// ============================================================================
// 仅在完成编辑或正常切出时调用；旋转不写 Flash，无修改直接归还。
// 保存失败保留 RAM 中的修改和脏标志，调用方应当留在原页面，允许用户再次尝试。
static OS_RESULT savePresets(PomodoroState *self)
{
    if (self->presetsDirty == 0U) return OS_ACCEPT;
    PomodoroRecord record = {.magic = POMODORO_DATA_MAGIC, .presets = self->presets};
    AppData data;
    memcpy(data.data, &record, sizeof(record));
    OS_RESULT result = OSI.saveAppData_Block(&data);
    self->saveFailed = result != OS_ACCEPT;
    self->dirty = 1U;
    if (result == OS_ACCEPT) self->presetsDirty = 0U;
    return result;
}

// ============================================================================
// 剩余秒数换算，负责统一向上取整，保证显示与秒级刷新采用相同规则。
// ============================================================================
static uint32_t secondsRemaining(const PomodoroState *self)
{
    return (self->remainingTicks + TICKS_PER_SECOND - 1U) / TICKS_PER_SECOND;
}

// ============================================================================
// 时间业务推进，负责按真实系统节拍推进倒计时、专注/休息边界及到时提示。
// ============================================================================
// 1. 使用同一时基的无符号差值；2. 暂停以外的计时页扣减时间；3. 维护提示超时。
// 输入先推进旧状态再执行开始、暂停或继续，避免把输入前的时间计入新状态。
static void advanceTime(PomodoroState *self, uint32_t now)
{
    // 1. 回调与 service 共用一个时间戳，同一节拍内重复调用不会重复扣减。
    uint32_t elapsed = now - self->lastTick5ms;
    self->lastTick5ms = now;
    uint32_t oldSeconds = secondsRemaining(self);

    // 2. 最多跨专注和休息两个阶段，超出的节拍继续抵扣休息，不逐节拍补算。
    if (self->page == PAGE_TIMER && self->paused == 0U && elapsed != 0U) {
        if (elapsed < self->remainingTicks) {
            self->remainingTicks -= elapsed;
        } else {
            elapsed -= self->remainingTicks;
            uint32_t breakTicks = self->presets.items[self->selectedPreset].breakMinutes *
                                  TICKS_PER_MINUTE;
            if (self->inBreak == 0U && elapsed < breakTicks) {
                self->inBreak = 1U;
                self->remainingTicks = breakTicks - elapsed;
            } else {
                self->page = PAGE_PREVIEW;
                self->remainingTicks = 0U;
                self->inBreak = self->paused = 0U;
            }
            self->noticeVisible = 1U;
            self->noticeStartedAt = now;
            self->dirty = 1U;
            (void)OSI.buzzerPlay(BUZZER_TONE_C6, OS_USE_DEFAULT, ALERT_DURATION_TICKS);
        }
    }
    if (secondsRemaining(self) != oldSeconds) self->dirty = 1U;

    // 3. 到时声音由系统负责停止；本应用仅负责两秒后移除画面提示。
    if (self->noticeVisible != 0U && now - self->noticeStartedAt >= NOTICE_DURATION_TICKS) {
        self->noticeVisible = 0U;
        self->dirty = 1U;
    }
}

// ============================================================================
// 提示确认，负责在用户明确操作时清除到时信息并停止提示音。
// ============================================================================
static void acknowledgeNotice(PomodoroState *self)
{
    if (self->noticeVisible == 0U) return;
    self->noticeVisible = 0U;
    (void)OSI.buzzerStop();
}

// ============================================================================
// 文本绘制，负责计算本应用短文本长度并分发给 OSI，不保留源字符串地址。
// ============================================================================
static OS_RESULT putText(uint8_t page, const char *text)
{
    uint8_t length = 0U;
    while (length < GAME_TEXT_COLUMNS && text[length] != '\0') ++length;
    return OSI.setString(page, text, length);
}

// ============================================================================
// 字模复制，负责将现有 Flash 字模按 32 位字搬入本次回调借用的后台显存。
// ============================================================================
// x 必须按四字节对齐，调用方保证整个矩形处于屏幕内，源数据至少包含矩形所需字数。
static void drawWords(uint8_t *pixels, uint8_t x, uint8_t firstPage,
                      const uint32_t *words, uint8_t widthWords, uint8_t pageCount)
{
    const PomodoroWord *source = (const PomodoroWord *)words;
    for (uint8_t page = 0U; page < pageCount; ++page) {
        PomodoroWord *target = (PomodoroWord *)&pixels[(firstPage + page) * OS_DISPLAY_WIDTH + x];
        for (uint8_t column = 0U; column < widthWords; ++column) *target++ = *source++;
    }
}

// ============================================================================
// 大字数字绘制，负责定位现有字模中的单个数字，并按字搬入后台显存。
// ============================================================================
static void drawDigit(uint8_t *pixels, const DigitFont *font,
                      uint8_t x, uint8_t firstPage, uint8_t value)
{
    uint16_t glyphWords = (uint16_t)(font->widthWords * font->pageCount);
    drawWords(pixels, x, firstPage, font->glyphs + value * glyphWords,
              font->widthWords, font->pageCount);
}

// ============================================================================
// 倒计时绘制，负责复用旧版 MM:SS 大字字模，所有横坐标均按四字节对齐。
// ============================================================================
static void drawCountdown(const PomodoroState *self, uint8_t *pixels)
{
    uint32_t seconds = secondsRemaining(self);
    uint8_t minutes = (uint8_t)(seconds / 60U);
    uint8_t width = (uint8_t)(CountdownDigits.widthWords * 4U);
    uint8_t left = (uint8_t)(((OS_DISPLAY_WIDTH - (4U * width + 20U)) / 2U) & ~3U);
    drawDigit(pixels, &CountdownDigits, left, 2U, minutes / 10U);
    drawDigit(pixels, &CountdownDigits, (uint8_t)(left + width + 4U), 2U, minutes % 10U);
    drawWords(pixels, (uint8_t)(left + 2U * width + 8U), 2U,
              CountdownColon, 1U, CountdownDigits.pageCount);
    drawDigit(pixels, &CountdownDigits, (uint8_t)(left + 2U * width + 16U), 2U,
              (uint8_t)(seconds % 60U / 10U));
    drawDigit(pixels, &CountdownDigits, (uint8_t)(left + 3U * width + 20U), 2U,
              (uint8_t)(seconds % 10U));
}

// ============================================================================
// 预设时长行绘制，负责显示专注或休息分钟数，并标出当前编辑目标。
// ============================================================================
static OS_RESULT durationRow(uint8_t page, const char *name, uint8_t minutes, uint8_t selected)
{
    char line[GAME_TEXT_COLUMNS + 1U];
    for (uint8_t index = 0U; index < GAME_TEXT_COLUMNS; ++index) line[index] = ' ';
    line[GAME_TEXT_COLUMNS] = '\0';
    line[0] = selected != 0U ? '>' : ' ';
    for (uint8_t index = 0U; name[index] != '\0'; ++index) line[2U + index] = name[index];
    GameDraw_Digits(&line[12], minutes, 2U);
    memcpy(&line[15], "min", 3U);
    return OSI.setString(page, line, GAME_TEXT_COLUMNS);
}

// ============================================================================
// 预设页面绘制，负责显示三种导航状态共用的时长卡片，数量入口不访问预设数组。
// ============================================================================
static OS_RESULT drawPreset(const PomodoroState *self)
{
    OS_RESULT result;
    if (self->page == PAGE_HOME && self->selectedPreset == self->presets.count) {
        result = putText(0U, "Preset count");
        if (result != OS_ACCEPT) return result;
        char line[] = "Visible presets: 0";
        line[17] = (char)('0' + self->presets.count);
        result = putText(3U, line);
        if (result != OS_ACCEPT) return result;
        result = putText(6U, "Hold: Root");
        if (result != OS_ACCEPT) return result;
        return putText(7U, "Click: edit count");
    }

    char title[] = "Edit preset 1";
    title[12] = (char)('1' + self->selectedPreset);
    result = putText(0U, self->page == PAGE_EDIT_PRESET ? title : title + 5);
    if (result != OS_ACCEPT) return result;
    result = putText(1U, self->page == PAGE_EDIT_PRESET ? "Hold: save / Root" : "Hold: Root");
    if (result != OS_ACCEPT) return result;
    const Preset *preset = &self->presets.items[self->selectedPreset];
    result = durationRow(2U, "Focus", preset->focusMinutes,
                         self->page == PAGE_EDIT_PRESET && self->editingBreak == 0U);
    if (result != OS_ACCEPT) return result;
    result = durationRow(4U, "Break", preset->breakMinutes,
                         self->page == PAGE_EDIT_PRESET && self->editingBreak != 0U);
    if (result != OS_ACCEPT) return result;
    const char *message = self->page == PAGE_HOME ? "Rotate: presets" :
                          (self->page == PAGE_EDIT_PRESET ? "Rotate: minutes" :
                           (self->noticeVisible != 0U ? "Break complete" : "Ready"));
    if (self->saveFailed != 0U) message = "Save failed: retry";
    result = putText(6U, message);
    if (result != OS_ACCEPT) return result;
    return putText(7U, self->page == PAGE_HOME ? "Click open / Dbl edit" :
                   (self->page == PAGE_EDIT_PRESET ? "Click next/Dbl save" : "Click start/Dbl back"));
}

// ============================================================================
// 画面提交，负责按当前页面绘图，提交后立即归还借用的显存指针。
// ============================================================================
static OS_RESULT draw(PomodoroState *self)
{
    OS_RESULT result = OSI.clearBuffer();
    if (result != OS_ACCEPT) return result;
    uint8_t *pixels = OSI.getFrameBuffer();
    if (self->page == PAGE_TIMER) {
        const char *heading = self->inBreak != 0U ? "Break" : "Focus";
        if (self->paused != 0U) heading = self->inBreak != 0U ? "Break / Paused" : "Focus / Paused";
        else if (self->noticeVisible != 0U && self->inBreak != 0U) heading = "Break / Focus done";
        result = putText(0U, heading);
        if (result != OS_ACCEPT) return result;
        result = putText(1U, "Hold: Root");
        if (result != OS_ACCEPT) return result;
        drawCountdown(self, pixels);
        result = putText(7U, self->paused != 0U ? "Click play/Dbl exit" : "Click pause/Dbl exit");
    } else if (self->page == PAGE_EDIT_COUNT) {
        result = putText(0U, "Preset count");
        if (result != OS_ACCEPT) return result;
        result = putText(1U, "Rotate: 1..3");
        if (result != OS_ACCEPT) return result;
        uint8_t left = (uint8_t)(((OS_DISPLAY_WIDTH - SettingDigits.widthWords * 4U) / 2U) & ~3U);
        drawDigit(pixels, &SettingDigits, left, 2U, self->presets.count);
        result = putText(6U, self->saveFailed != 0U ? "Save failed: retry" : "Hold: save / Root");
        if (result != OS_ACCEPT) return result;
        result = putText(7U, "Click/Dbl: save");
    } else {
        result = drawPreset(self);
    }
    if (result != OS_ACCEPT) return result;
    result = OSI.flush();
    if (result == OS_ACCEPT) self->dirty = 0U;
    return result;
}

// ============================================================================
// 旋转分发，负责循环选择预设或按范围修改当前时长/可见数量，不在旋转时写 Flash。
// ============================================================================
static void rotate(int32_t steps)
{
    PomodoroState *self = App_GetMemory();
    advanceTime(self, OSI.getSysTick5ms());
    if (self->page == PAGE_HOME) {
        int32_t count = self->presets.count + 1;
        int32_t next = ((int32_t)self->selectedPreset + steps) % count;
        if (next < 0) next += count;
        self->selectedPreset = (uint8_t)next;
    } else if (self->page == PAGE_EDIT_PRESET || self->page == PAGE_EDIT_COUNT) {
        uint8_t *target = &self->presets.count;
        int32_t minimum = 1;
        int32_t maximum = POMODORO_PRESET_CAPACITY;
        if (self->page == PAGE_EDIT_PRESET) {
            Preset *preset = &self->presets.items[self->selectedPreset];
            target = self->editingBreak != 0U ? &preset->breakMinutes : &preset->focusMinutes;
            maximum = MAX_MINUTES;
        }
        int32_t value = *target + steps;
        if (value < minimum) value = minimum;
        if (value > maximum) value = maximum;
        if (*target != value) {
            *target = (uint8_t)value;
            self->presetsDirty = 1U;
        }
        if (self->page == PAGE_EDIT_COUNT) self->selectedPreset = self->presets.count;
    } else return;
    self->saveFailed = 0U;
    self->dirty = 1U;
}

// ============================================================================
// 正转回调，负责以正步数切换选中项或增加当前编辑值。
// ============================================================================
static void onForward(uint16_t steps)
{
    rotate((int32_t)steps);
}

// ============================================================================
// 反转回调，负责以负步数切换选中项或减少当前编辑值。
// ============================================================================
static void onReverse(uint16_t steps)
{
    rotate(-(int32_t)steps);
}

// ============================================================================
// 单击回调，负责进入预览、开始计时、暂停/继续，或切换预设编辑目标。
// ============================================================================
// 预设数量页单击完成编辑并保存；其他编辑页通过双击完成并保存。
static void onClick(void)
{
    PomodoroState *self = App_GetMemory();
    advanceTime(self, OSI.getSysTick5ms());
    acknowledgeNotice(self);
    self->dirty = 1U;
    switch (self->page) {
    case PAGE_HOME:
        self->page = self->selectedPreset == self->presets.count ? PAGE_EDIT_COUNT : PAGE_PREVIEW;
        break;
    case PAGE_PREVIEW:
        self->remainingTicks = self->presets.items[self->selectedPreset].focusMinutes * TICKS_PER_MINUTE;
        self->inBreak = self->paused = 0U;
        self->page = PAGE_TIMER;
        break;
    case PAGE_TIMER:
        self->paused ^= 1U;
        break;
    case PAGE_EDIT_PRESET:
        self->editingBreak ^= 1U;
        break;
    case PAGE_EDIT_COUNT:
        if (savePresets(self) == OS_ACCEPT) self->page = PAGE_HOME;
        break;
    }
}

// ============================================================================
// 双击回调，负责从首页编辑预设、从预览/计时页返回，或完成整组预设编辑并保存。
// ============================================================================
// 保存失败留在编辑页，RAM 中的修改不丢失；重试双击或长按退出时会再次尝试保存。
static void onDoubleClick(void)
{
    PomodoroState *self = App_GetMemory();
    advanceTime(self, OSI.getSysTick5ms());
    acknowledgeNotice(self);
    self->dirty = 1U;
    switch (self->page) {
    case PAGE_HOME:
        self->editingBreak = 0U;
        self->page = self->selectedPreset == self->presets.count ? PAGE_EDIT_COUNT : PAGE_EDIT_PRESET;
        break;
    case PAGE_PREVIEW:
        self->page = PAGE_HOME;
        break;
    case PAGE_TIMER:
        self->page = PAGE_PREVIEW;
        self->remainingTicks = 0U;
        self->inBreak = self->paused = 0U;
        break;
    case PAGE_EDIT_PRESET:
    case PAGE_EDIT_COUNT:
        if (savePresets(self) == OS_ACCEPT) self->page = PAGE_HOME;
        break;
    }
}

// ============================================================================
// 长按回调，负责请求返回桌面，实际保存由管理器随后调用 exit 统一完成。
// ============================================================================
static void onLongPress(void)
{
    (void)OSI.requestSwitch(0U);
}

// ============================================================================
// 应用初始化，负责加载自己的预设、记录业务时基并提交首页，音量采用系统默认值。
// ============================================================================
static OS_RESULT init(void)
{
    PomodoroState *self = App_GetMemory();
    loadPresets(self);
    self->lastTick5ms = OSI.getSysTick5ms();
    self->dirty = 1U;
    OS_RESULT result = draw(self);
    if (result == OS_ACCEPT) (void)OSI.buzzerPlay(BUZZER_TONE_A4, OS_USE_DEFAULT, 6U);
    return result;
}

// ============================================================================
// 主循环服务，负责推进计时和到时提示，仅在剩余秒数或页面发生变化后重绘。
// ============================================================================
// 不独占设备服务或输入识别；时间戳与输入回调共用，elapsedTicks 不再用于重复扣减。
static void service(uint32_t elapsedTicks)
{
    (void)elapsedTicks;
    PomodoroState *self = App_GetMemory();
    advanceTime(self, OSI.getSysTick5ms());
    if (self->dirty != 0U) (void)draw(self);
}

// ============================================================================
// 正常退出，负责保存尚未提交的预设，成功后停止声音并允许复用共享应用区。
// ============================================================================
// 保存失败拒绝切出，保留运行状态供重试；超时强退由系统直接丢弃，不调用本函数。
static OS_RESULT exitApp(void)
{
    PomodoroState *self = App_GetMemory();
    OS_RESULT result = savePresets(self);
    if (result != OS_ACCEPT) return result;
    (void)OSI.buzzerStop();
    return OS_ACCEPT;
}

static const AppImage Image = {.ramSize = sizeof(PomodoroState)};

const AppDescriptor g_PomodoroApp = {
    .name = "Pomodoro",
    .Logo = &PomodoroLogo,
    .image = &Image,
    .ops = {.init = init, .service = service, .exit = exitApp},
    .input = {
        .onForward = onForward,
        .onReverse = onReverse,
        .onClick = onClick,
        .onDoubleClick = onDoubleClick,
        .onLongPress = onLongPress,
    },
};

#include "Root.h"
#include "RootIcons.h"
#include <string.h>

enum {
    ROOT_PAGE_APPS = 0U,
    ROOT_PAGE_SETTINGS,
    SETTING_VOLUME = 0U,
    SETTING_CONTRAST,
    SETTING_SAVE,
    SETTING_BACK,
    SETTING_COUNT,
    LINE_CHARACTERS = 21U,
    PREVIEW_TICKS = 20U,
};

/* 仅持有桌面交互和设置草稿，系统当前默认值由 APPManager 独立常驻持有。 */
typedef struct {
    SystemSettings draft; // 本次设置编辑的副本，仅在明确保存时写入 0 号 AppData。
    uint8_t appCount; // 注册表总数，包含 Root；应用表在固件运行期间固定。
    uint8_t appSelection; // 桌面选择项，先列出 1～N 号应用，最后一项为系统设置。
    uint8_t settingSelection; // 设置页当前选择的音量、对比度、保存或返回项。
    uint8_t page; // 当前处于应用选择页或系统设置页。
    uint8_t editing; // 正在调整数值的标志位，单击结束编辑，长按取消并返回桌面。
    uint8_t dirty; // 画面需要重绘的标志位，由输入置位，成功提交后清零。
    uint8_t showResult; // 最近一次保存或切换请求的结果提示标志位，后续操作时清零。
    OS_RESULT lastResult; // 最近一次保存或切换请求结果，仅供桌面提示使用。
} RootState;

_Static_assert(sizeof(RootState) % 4U == 0U, "Root RAM size must be word aligned");

// ============================================================================
// 文本绘制，负责将 Flash 中的标题或应用名限制在屏幕一行内。
// ============================================================================
static OS_RESULT putText(uint8_t page, const char *text)
{
    uint8_t length = 0U;
    while (length < LINE_CHARACTERS && text[length] != '\0') ++length;
    return OSI.setString(page, text, length);
}

// ============================================================================
// 居中文本绘制，负责在桌面标题、应用名和操作提示前补空格。
// ============================================================================
static OS_RESULT putCentered(uint8_t page, const char *text)
{
    char line[LINE_CHARACTERS + 1U];
    uint8_t length = 0U;
    while (length < LINE_CHARACTERS && text[length] != '\0') ++length;
    uint8_t padding = (uint8_t)((LINE_CHARACTERS - length + 1U) / 2U);
    for (uint8_t index = 0U; index < padding; ++index) line[index] = ' ';
    for (uint8_t index = 0U; index < length; ++index) line[padding + index] = text[index];
    line[padding + length] = '\0';
    return OSI.setString(page, line, (uint8_t)(padding + length));
}

// ============================================================================
// 桌面图标绘制，负责将 Flash 位图居中复制到后台显存，并绘制两侧导航箭头。
// ============================================================================
// 显存仅在本次调用借用，返回前不提交，不跨后续 flush 或 OLED_Service 保留地址。
static void drawLogo(const Logo *logo)
{
    uint8_t *pixels = OSI.getFrameBuffer();
    uint8_t firstColumn = (OS_DISPLAY_WIDTH - APP_LOGO_WIDTH) / 2U;
    for (uint8_t page = 0U; page < APP_LOGO_PAGES; ++page) {
        for (uint8_t column = 0U; column < APP_LOGO_WIDTH; ++column) {
            pixels[(page + 2U) * OS_DISPLAY_WIDTH + firstColumn + column] =
                logo->logo[page * APP_LOGO_WIDTH + column];
        }
    }
    // 两个 7 像素高的细线箭头，与图标的视觉中心对齐。
    for (uint8_t step = 0U; step < 4U; ++step) {
        uint8_t upper = (uint8_t)(31U - step);
        uint8_t lower = (uint8_t)(31U + step);
        uint8_t left = (uint8_t)(18U + step);
        uint8_t right = (uint8_t)(109U - step);
        pixels[(upper / 8U) * OS_DISPLAY_WIDTH + left] |= (uint8_t)(1U << (upper % 8U));
        pixels[(lower / 8U) * OS_DISPLAY_WIDTH + left] |= (uint8_t)(1U << (lower % 8U));
        pixels[(upper / 8U) * OS_DISPLAY_WIDTH + right] |= (uint8_t)(1U << (upper % 8U));
        pixels[(lower / 8U) * OS_DISPLAY_WIDTH + right] |= (uint8_t)(1U << (lower % 8U));
    }
}

// ============================================================================
// 数值绘制，负责在短标题后追加无符号十进制数，不依赖格式化库。
// ============================================================================
// 标题最多 16 字符，uint16_t 最多 5 位，文本仅在本次调用期间借用。
static OS_RESULT putValue(uint8_t page, const char *label, uint16_t value)
{
    char line[LINE_CHARACTERS + 1U];
    char digits[5];
    uint8_t length = 0U;
    uint8_t digitCount = 0U;
    while (length < 16U && label[length] != '\0') {
        line[length] = label[length];
        ++length;
    }
    do {
        digits[digitCount++] = (char)('0' + value % 10U);
        value = (uint16_t)(value / 10U);
    } while (value != 0U);
    while (digitCount != 0U) line[length++] = digits[--digitCount];
    line[length] = '\0';
    return OSI.setString(page, line, length);
}

// ============================================================================
// 应用选择页绘制，负责显示注册表应用，并将系统设置追加为最后一项。
// ============================================================================
static OS_RESULT drawApps(const RootState *self)
{
    OS_RESULT result = putCentered(0U, "GameOS");
    if (result != OS_ACCEPT) return result;
    // 注册表最多 10 项，两个十进制字符足以显示包含系统设置的菜单页码。
    char position[] = "00 / 00";
    uint8_t number = (uint8_t)(self->appSelection + 1U);
    position[0] = (char)('0' + number / 10U);
    position[1] = (char)('0' + number % 10U);
    position[5] = (char)('0' + self->appCount / 10U);
    position[6] = (char)('0' + self->appCount % 10U);
    result = putCentered(1U, position);
    if (result != OS_ACCEPT) return result;
    uint8_t settingsSelected = self->appSelection == self->appCount - 1U;
    const char *name = settingsSelected != 0U ? "System settings" :
                       OSI.getAppName((uint8_t)(self->appSelection + 1U));
    const Logo *logo = settingsSelected != 0U ? &SettingsLogo :
                       OSI.getAppLogo((uint8_t)(self->appSelection + 1U));
    drawLogo(logo);
    result = putCentered(6U, name);
    if (result != OS_ACCEPT) return result;
    return putCentered(7U, self->showResult != 0U ? "Switch rejected" : "Rotate / Click");
}

// ============================================================================
// 设置页绘制，负责显示草稿数值、编辑目标和最近一次保存结果。
// ============================================================================
static OS_RESULT drawSettings(const RootState *self)
{
    OS_RESULT result = putText(0U, "System settings");
    if (result != OS_ACCEPT) return result;
    result = putText(1U, "Hold: cancel/back");
    if (result != OS_ACCEPT) return result;
    const char *label = self->settingSelection == SETTING_VOLUME ?
                        (self->editing != 0U ? "* Volume: " : "> Volume: ") : "  Volume: ";
    result = putValue(2U, label, self->draft.volume);
    if (result != OS_ACCEPT) return result;
    label = self->settingSelection == SETTING_CONTRAST ?
            (self->editing != 0U ? "* Contrast: " : "> Contrast: ") : "  Contrast: ";
    result = putValue(3U, label, self->draft.contrast);
    if (result != OS_ACCEPT) return result;
    result = putText(4U, self->settingSelection == SETTING_SAVE ? "> Save" : "  Save");
    if (result != OS_ACCEPT) return result;
    result = putText(5U, self->settingSelection == SETTING_BACK ? "> Back" : "  Back");
    if (result != OS_ACCEPT) return result;
    const char *message = self->editing != 0U ? "Rotate: value" : "Rotate: select";
    if (self->showResult != 0U) {
        message = self->lastResult == OS_ACCEPT ? "Saved" :
                  (self->lastResult == OS_REJECT ? "Save rejected" : "Save failed");
    }
    result = putText(6U, message);
    if (result != OS_ACCEPT) return result;
    return putText(7U, self->editing != 0U ? "Click: done" : "Click: select");
}

// ============================================================================
// 桌面画面提交，负责清空后台显存、绘制当前页面，提交成功后归还重绘标志位。
// ============================================================================
static OS_RESULT draw(RootState *self)
{
    OS_RESULT result = OSI.clearBuffer();
    if (result != OS_ACCEPT) return result;
    result = self->page == ROOT_PAGE_APPS ? drawApps(self) : drawSettings(self);
    if (result != OS_ACCEPT) return result;
    result = OSI.flush();
    if (result == OS_ACCEPT) self->dirty = 0U;
    return result;
}

// ============================================================================
// 列表选择换算，负责将正反转步数按列表长度循环折返。
// ============================================================================
// 调用方保证 count 非零；旋转步数先提升为 int32_t，避免负值被无符号运算吞掉。
static uint8_t moveSelection(uint8_t selection, int32_t steps, uint8_t count)
{
    int32_t next = ((int32_t)selection + steps) % count;
    if (next < 0) next += count;
    return (uint8_t)next;
}

// ============================================================================
// 旋转分发，负责切换选择项，或调整设置草稿并预览声音和对比度。
// ============================================================================
// 1. 桌面和未编辑设置页循环选项；2. 编辑期间按音量 0～5、对比度 0～255 限幅。
static void rotate(int32_t steps)
{
    RootState *self = App_GetMemory();
    self->showResult = 0U;
    self->dirty = 1U;
    // 1. 桌面排除 Root 自身，并用最后一项承载系统设置，因此菜单长度等于 appCount。
    if (self->page == ROOT_PAGE_APPS) {
        self->appSelection = moveSelection(self->appSelection, steps, self->appCount);
        return;
    }
    if (self->editing == 0U) {
        self->settingSelection = moveSelection(self->settingSelection, steps, SETTING_COUNT);
        return;
    }

    // 2. 修改的仅是共享 RAM 中的草稿，预览不会更新管理器默认值或写入 Flash。
    uint8_t volumeSelected = self->settingSelection == SETTING_VOLUME;
    int32_t value = (volumeSelected != 0U ? self->draft.volume : self->draft.contrast) + steps;
    int32_t maximum = volumeSelected != 0U ? 5 : UINT8_MAX;
    if (value < 0) value = 0;
    if (value > maximum) value = maximum;
    if (volumeSelected != 0U) {
        self->draft.volume = (uint8_t)value;
        (void)OSI.buzzerPlay(BUZZER_TONE_A4, (int16_t)value, PREVIEW_TICKS);
    } else {
        self->draft.contrast = (uint8_t)value;
        (void)OSI.setContrast((int16_t)value);
    }
}

// ============================================================================
// 正转回调，负责以正步数更新桌面选择或设置草稿。
// ============================================================================
static void onForward(uint16_t steps)
{
    rotate((int32_t)steps);
}

// ============================================================================
// 反转回调，负责以负步数更新桌面选择或设置草稿。
// ============================================================================
static void onReverse(uint16_t steps)
{
    rotate(-(int32_t)steps);
}

// ============================================================================
// 设置页退出，负责停止预览、恢复系统默认对比度，并放弃未保存的草稿。
// ============================================================================
static void leaveSettings(RootState *self)
{
    (void)OSI.buzzerStop();
    (void)OSI.setContrast(OS_USE_DEFAULT);
    self->page = ROOT_PAGE_APPS;
    self->editing = 0U;
    self->showResult = 0U;
    self->dirty = 1U;
}

// ============================================================================
// 单击回调，负责请求应用跳转，或进入设置、结束编辑及明确保存设置。
// ============================================================================
// 1. 桌面应用仅提交切换请求；2. 设置编辑只改草稿；3. Save 通过自己的 16B AppData 提交。
static void onClick(void)
{
    RootState *self = App_GetMemory();
    self->showResult = 0U;
    self->dirty = 1U;
    // 1. 应用序号等于菜单序号加一，最后一项不发起切换，而是打开本应用的设置页。
    if (self->page == ROOT_PAGE_APPS) {
        if (self->appSelection < self->appCount - 1U) {
            self->lastResult = OSI.requestSwitch((uint8_t)(self->appSelection + 1U));
            self->showResult = self->lastResult != OS_ACCEPT;
        } else {
            self->lastResult = OSI.getSystemSettings(&self->draft);
            if (self->lastResult != OS_ACCEPT) return;
            self->page = ROOT_PAGE_SETTINGS;
            self->settingSelection = SETTING_VOLUME;
            self->editing = 0U;
        }
        return;
    }

    // 2. 单击结束编辑不写 Flash，必须选中 Save 才会保存整份设置草稿。
    if (self->editing != 0U) {
        self->editing = 0U;
        return;
    }
    if (self->settingSelection == SETTING_VOLUME || self->settingSelection == SETTING_CONTRAST) {
        self->editing = 1U;
    } else if (self->settingSelection == SETTING_SAVE) {
        // 3. 其余保留字节由聚合初始化清零，保存成功后默认值由 APPManager 更新。
        RootAppData record = {.magic = ROOT_APP_DATA_MAGIC, .settings = self->draft};
        AppData data;
        memcpy(data.data, &record, sizeof(record));
        self->lastResult = OSI.saveAppData_Block(&data);
        self->showResult = 1U;
    } else {
        leaveSettings(self);
    }
}

// ============================================================================
// 长按回调，负责从系统设置返回桌面，未保存的值不进入系统默认配置。
// ============================================================================
static void onLongPress(void)
{
    RootState *self = App_GetMemory();
    if (self->page == ROOT_PAGE_SETTINGS) leaveSettings(self);
}

// ============================================================================
// Root 初始化，负责枚举静态应用表、读取管理器默认值并准备首帧。
// ============================================================================
static OS_RESULT init(void)
{
    RootState *self = App_GetMemory();
    self->appCount = OSI.getAppCount();
    if (self->appCount == 0U) return OS_ERROR;
    OS_RESULT result = OSI.getSystemSettings(&self->draft);
    if (result != OS_ACCEPT) return result;
    self->dirty = 1U;
    return draw(self);
}

// ============================================================================
// Root 主循环服务，负责在输入改变画面后绘图，不等待节拍、不阻塞设备传输。
// ============================================================================
static void service(uint32_t elapsedTicks)
{
    (void)elapsedTicks;
    RootState *self = App_GetMemory();
    if (self->dirty != 0U) (void)draw(self);
}

/* 运行状态仅位于共享 App RAM，退出后可被其他应用覆盖，不持有系统默认值的唯一副本。 */
static const AppImage Image = {
    .ramSize = sizeof(RootState),
};

const AppDescriptor g_RootApp = {
    .name = "Root",
    .Logo = &RootLogo,
    .image = &Image,
    .ops = {
        .init = init,
        .service = service,
    },
    .input = {
        .onForward = onForward,
        .onReverse = onReverse,
        .onClick = onClick,
        .onLongPress = onLongPress,
    },
};

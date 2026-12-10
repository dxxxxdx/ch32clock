#include "OSInterface.h"
#include "APPManager.h"
#include "BSP/clocktick.h"
#include "BSP/random.h"
#include "Component/buzzer/buzzer.h"
#include "Component/oled/oled.h"

_Static_assert((uint32_t)OS_DISPLAY_WIDTH == OLED_WIDTH &&
               (uint32_t)OS_DISPLAY_PAGES == OLED_PAGES,
               "Public framebuffer layout must match OLED");

// ============================================================================
// 显示结果转换，负责将组件状态统一映射为公共接口结果。
// ============================================================================
static OS_RESULT displayResult(OLED_STATUS result)
{
    switch (result) {
    case OLED_OK: return OS_ACCEPT;
    case OLED_BUSY:
    case OLED_INVALID_ARGUMENT: return OS_REJECT;
    default: return OS_ERROR;
    }
}

// ============================================================================
// 后台显存借用，负责返回当前板载 OLED 的后台像素区。
// ============================================================================
static uint8_t *getFrameBuffer(void)
{
    return g_OLED.backBuffer->oledData;
}

// ============================================================================
// 显存清空，负责分发给 OLED 组件清空后台画面。
// ============================================================================
static OS_RESULT clearBuffer(void)
{
    return displayResult(oled_clearBuffer(&g_OLED));
}

// ============================================================================
// 文本绘制，负责分发给 OLED 组件更新指定页的后台像素。
// ============================================================================
static OS_RESULT setString(uint8_t page, const char *text, uint8_t length)
{
    return displayResult(oled_setString(&g_OLED, page, text, length));
}

// ============================================================================
// 整页绘制，负责将调用期间借用的像素复制到 OLED 后台显存。
// ============================================================================
static OS_RESULT setPages(uint8_t firstPage, const uint8_t *data, uint8_t pageCount)
{
    return displayResult(oled_setPages(&g_OLED, firstPage, data, pageCount));
}

// ============================================================================
// 画面提交，负责设置 OLED 刷新请求，后续传输由系统周期服务推进。
// ============================================================================
static OS_RESULT flush(void)
{
    return displayResult(oled_Flush(&g_OLED));
}

// ============================================================================
// 对比度设置，负责更新 OLED 下一次提交时使用的参数。
// ============================================================================
static OS_RESULT setContrast(int16_t value)
{
    if (value < OS_USE_DEFAULT || value > UINT8_MAX) return OS_REJECT;
    uint8_t contrast = value == OS_USE_DEFAULT ? g_APPManager.settings.contrast : (uint8_t)value;
    oled_setContrast(&g_OLED, contrast);
    return OS_ACCEPT;
}

// ============================================================================
// 限时声音播放，负责读取统一时基，并将音调、音量和时长分发给板载蜂鸣器组件。
// ============================================================================
static OS_RESULT buzzerPlay(BuzzerTone tone, int16_t volume, uint32_t durationTicks)
{
    if (volume < OS_USE_DEFAULT || volume > 5) return OS_REJECT;
    uint8_t level = volume == OS_USE_DEFAULT ? g_APPManager.settings.volume : (uint8_t)volume;
    Buzzer_Play(&g_Buzzer, tone, level, ClockTick5ms, durationTicks);
    return OS_ACCEPT;
}

// ============================================================================
// 声音停止，负责立即关闭板载蜂鸣器输出。
// ============================================================================
static OS_RESULT buzzerStop(void)
{
    Buzzer_Stop(&g_Buzzer);
    return OS_ACCEPT;
}

// ============================================================================
// 系统节拍读取，负责返回中断维护的当前 5ms 节拍。
// ============================================================================
static uint32_t getSysTick5ms(void)
{
    return ClockTick5ms;
}

// ============================================================================
// 启动随机种子读取，仅供应用读取 HSE 起振计时结果。
// ============================================================================
static uint32_t getRandom(void)
{
    return HSERandom;
}

// ============================================================================
// 应用数据读取，负责由唯一管理器定位当前应用并复制其 16B 槽位。
// ============================================================================
static OS_RESULT loadAppData(AppData *appData)
{
    BSP_AppGuard_Pause(&g_APPManager.runtime.guard);
    OS_RESULT result = APPManager_LoadAppData(&g_APPManager, appData);
    BSP_AppGuard_Resume(&g_APPManager.runtime.guard);
    return result;
}

// ============================================================================
// 应用数据保存，负责由唯一管理器合并当前应用槽位并同步提交。
// ============================================================================
static OS_RESULT saveAppData_Block(const AppData *appData)
{
    BSP_AppGuard_Pause(&g_APPManager.runtime.guard);
    OS_RESULT result = APPManager_SaveAppData_Block(&g_APPManager, appData);
    BSP_AppGuard_Resume(&g_APPManager.runtime.guard);
    return result;
}

// ============================================================================
// 应用切换请求，负责核对注册表序号并向唯一管理器记录待切换目标。
// ============================================================================
// 仅写入 pending；当前回调继续执行，主循环在本轮回调全部归还后处理切换。
static OS_RESULT requestSwitch(uint8_t appIndex)
{
    if (appIndex >= g_APPManager.appCount) return OS_REJECT;
    return APPManager_RequestSwitch(&g_APPManager, g_APPManager.apps[appIndex]);
}

// ============================================================================
// 应用枚举，负责向桌面提供包含 Root 的注册表应用总数。
// ============================================================================
static uint8_t getAppCount(void)
{
    return g_APPManager.appCount;
}

// ============================================================================
// 应用名称读取，负责检查注册表序号后借用常驻 Flash 名称。
// ============================================================================
static const char *getAppName(uint8_t appIndex)
{
    if (appIndex >= g_APPManager.appCount) return NULL;
    return g_APPManager.apps[appIndex]->name;
}

// ============================================================================
// 系统设置读取，负责复制管理器常驻默认值，不读取 Flash 或借用 Root 运行区。
// ============================================================================
static OS_RESULT getSystemSettings(SystemSettings *settings)
{
    *settings = g_APPManager.settings;
    return OS_ACCEPT;
}

// ============================================================================
// 应用图标读取，负责检查注册表序号后引用常驻 Flash 位图。
// ============================================================================
static const Logo *getAppLogo(uint8_t appIndex)
{
    if (appIndex >= g_APPManager.appCount) return NULL;
    return g_APPManager.apps[appIndex]->Logo;
}

/* 全局只读 op 表常驻 Flash，板载组件已通过各自的 CH32 适配层绑定 BSP。 */
const AppServices OSI __attribute__((section(".rodata.OSI"))) = {
    .getFrameBuffer = getFrameBuffer,
    .clearBuffer = clearBuffer,
    .setString = setString,
    .setPages = setPages,
    .flush = flush,
    .setContrast = setContrast,
    .buzzerPlay = buzzerPlay,
    .buzzerStop = buzzerStop,
    .getSysTick5ms = getSysTick5ms,
    .getRandom = getRandom,
    .loadAppData = loadAppData,
    .saveAppData_Block = saveAppData_Block,
    .requestSwitch = requestSwitch,
    .getAppCount = getAppCount,
    .getAppName = getAppName,
    .getSystemSettings = getSystemSettings,
    .getAppLogo = getAppLogo,
};

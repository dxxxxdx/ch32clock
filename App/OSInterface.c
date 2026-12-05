#include "OSInterface.h"
#include "APPManager.h"
#include "BSP/clocktick.h"
#include "Component/buzzer/buzzer.h"
#include "Component/oled/oled.h"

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
static OS_RESULT setContrast(uint8_t value)
{
    oled_setContrast(&g_OLED, value);
    return OS_ACCEPT;
}

// ============================================================================
// 限时声音播放，负责读取统一时基并分发给板载蜂鸣器组件。
// ============================================================================
static OS_RESULT buzzerPlay(uint8_t volume, uint32_t durationTicks)
{
    Buzzer_Play(&g_Buzzer, volume, ClockTick5ms, durationTicks);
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
// 应用数据读取，负责由唯一管理器定位当前应用并复制其 16B 槽位。
// ============================================================================
static OS_RESULT loadAppData(AppData *appData)
{
    return APPManager_LoadAppData(&g_APPManager, appData);
}

// ============================================================================
// 应用数据保存，负责由唯一管理器合并当前应用槽位并同步提交。
// ============================================================================
static OS_RESULT saveAppData_Block(const AppData *appData)
{
    return APPManager_SaveAppData_Block(&g_APPManager, appData);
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
    .loadAppData = loadAppData,
    .saveAppData_Block = saveAppData_Block,
};

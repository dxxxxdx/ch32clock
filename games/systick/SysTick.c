#include "SysTick.h"
#include "SysTickLogo.h"
#include <string.h>

enum {
    SAVE_INTERVAL = 10,
    COUNTER_MAGIC = 0x31435453U,
};

/* 运行状态由应用独占，实际位于 tp 指向的共享应用区。 */
typedef struct {
    uint32_t pressCount; // 本应用持有的当前按下次数，仅由按下回调累加。
    uint32_t savedCount; // 最近一次成功保存或加载的计数，仅由存档业务更新。
    OS_RESULT storageResult; // 最近一次存档操作结果，供显示业务使用。
} SysTickState;

/* 单个 16B 存档槽的私有布局，标识用于区分其他格式及尚未使用的全零槽位。 */
typedef struct {
    uint32_t magic; // 小端存储时为 STC1，表示当前计数存档格式。
    uint32_t pressCount; // 最近一次十次边界成功保存的按下计数。
    uint8_t reserved[8]; // 本格式保留字节，保存时统一清零。
} CounterRecord;

_Static_assert(sizeof(CounterRecord) == sizeof(AppData), "Counter record must occupy one AppData slot");
_Static_assert(sizeof(SysTickState) % 4U == 0U, "App RAM size must be word aligned");

// ============================================================================
// 数值绘制，负责将一个 uint32_t 格式化为固定宽度的十进制文本。
// ============================================================================
// 1. 格式化为 10 位数字；2. 分发给 OSI 复制到指定显示页，提交由调用方统一完成。
static OS_RESULT drawNumber(uint8_t page, uint32_t value)
{
    // 1. uint32_t 最多需要 10 位十进制数字，文本仅在本次回调的栈上借用。
    char text[11];
    for (uint8_t position = 10U; position != 0U; --position) {
        text[position - 1U] = (char)('0' + value % 10U);
        value /= 10U;
    }
    text[10] = '\0';

    // 2. setString 在调用期间复制文本，返回后可立即归还临时缓冲。
    return OSI.setString(page, text, 10U);
}

// ============================================================================
// 应用绘图，负责显示真实节拍、RAM 计数、保存计数和最近一次存档结果。
// ============================================================================
// 读取 tp 运行状态，仅更新数值和结果所在页，最后统一提交后台画面。
static OS_RESULT draw(void)
{
    const SysTickState *state = App_GetMemory();
    OS_RESULT result = drawNumber(1U, OSI.getSysTick5ms());
    if (result != OS_ACCEPT) return result;
    result = drawNumber(3U, state->pressCount);
    if (result != OS_ACCEPT) return result;
    result = drawNumber(5U, state->savedCount);
    if (result != OS_ACCEPT) return result;

    const char *message = "Flash: error";
    if (state->storageResult == OS_ACCEPT) message = "Flash: saved";
    else if (state->storageResult == OS_REJECT) message = "Flash: empty";
    result = OSI.setString(7U, message, 12U);
    if (result != OS_ACCEPT) return result;
    return OSI.flush();
}

// ============================================================================
// 应用数据加载，负责读取自己的 16B 槽位并恢复最近一次保存的计数。
// ============================================================================
// 管理器已清零运行区；无记录或格式不匹配时保留零计数，读取失败结果用于显示。
static void loadCounter(SysTickState *state)
{
    AppData data;
    state->storageResult = OSI.loadAppData(&data);
    if (state->storageResult != OS_ACCEPT) return;

    CounterRecord record;
    memcpy(&record, data.data, sizeof(record));
    if (record.magic != COUNTER_MAGIC) {
        state->storageResult = OS_REJECT;
        return;
    }
    state->pressCount = record.pressCount;
    state->savedCount = record.pressCount;
}

// ============================================================================
// 按下回调，负责累加 RAM 计数，并在每十次边界同步保存自己的存档槽位。
// ============================================================================
// 1. 增加按下次数；2. 每到 10 的倍数构造 16B 存档并保存，成功后更新保存计数。
static void onPressed(void)
{
    SysTickState *state = App_GetMemory();
    // 1. 只统计消抖确认的按下沿，长按期间不会重复累加，到 uint32_t 上限时保持饱和。
    if (state->pressCount == UINT32_MAX) return;
    ++state->pressCount;

    // 2. 保存失败时保留 RAM 计数和上一保存值，下一个十次边界再次尝试。
    if (state->pressCount % SAVE_INTERVAL != 0U) return;
    CounterRecord record = {.magic = COUNTER_MAGIC, .pressCount = state->pressCount};
    AppData data;
    memcpy(data.data, &record, sizeof(record));
    state->storageResult = OSI.saveAppData_Block(&data);
    if (state->storageResult == OS_ACCEPT) state->savedCount = state->pressCount;
}

// ============================================================================
// 长按回调，负责向管理器提交返回 0 号 Root 的请求，当前回调归还后再切换。
// ============================================================================
static void onLongPress(void)
{
    (void)OSI.requestSwitch(0U);
}

// ============================================================================
// 应用初始化，负责恢复计数、绘制各项标题并提交首帧。
// ============================================================================
static OS_RESULT init(void)
{
    SysTickState *state = App_GetMemory();
    loadCounter(state);

    OS_RESULT result = OSI.clearBuffer();
    if (result != OS_ACCEPT) return result;
    result = OSI.setString(0U, "SysTick (5ms)", 13U);
    if (result != OS_ACCEPT) return result;
    result = OSI.setString(2U, "Button presses", 14U);
    if (result != OS_ACCEPT) return result;
    result = OSI.setString(4U, "Saved (every 10)", 16U);
    if (result != OS_ACCEPT) return result;
    result = OSI.setString(6U, "Hold: return to Root", 20U);
    if (result != OS_ACCEPT) return result;
    return draw();
}

// ============================================================================
// 应用主循环服务，负责获得每轮时间片，并在节拍变化后更新计数画面。
// ============================================================================
static void service(uint32_t elapsedTicks)
{
    // 主循环会持续分发时间片，本演示仅在真实计数变化后重新绘图。
    if (elapsedTicks == 0U) return;
    (void)draw();
}

/* 管理器进入应用时清零 12B 运行区，应用通过 tp 访问，初值镜像长度为零。 */
static const AppImage Image = {
    .ramSize = sizeof(SysTickState),
};

/* 描述符和只读镜像描述常驻 Flash，每十次按下保存一次，长按返回 Root。 */
const AppDescriptor g_SysTickApp = {
    .name = "SysTick",
    .Logo = &SysTickLogo,
    .image = &Image,
    .ops = {
        .init = init,
        .service = service,
    },
    .input = {
        .onPressed = onPressed,
        .onLongPress = onLongPress,
    },
};

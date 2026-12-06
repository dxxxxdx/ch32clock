//
// Created by dxxdx on 2026/12/5.
//

#include "APPManager.h"
#include "BSP/clocktick.h"
#include "Component/InternalFlash/InternalFlash_ch32.h"
#include "games/root/Root.h"
#include "games/pomodoro/Pomodoro.h"
#include "games/dino/Dino.h"
#include "games/flight/Flight.h"
#include "games/systick/SysTick.h"
#include <string.h>

enum {
    BUTTON_DEBOUNCE_TICKS = 4,
    BUTTON_DOUBLE_TICKS = 60,
    BUTTON_LONG_TICKS = 140,
};

typedef uint32_t APPManagerWord __attribute__((may_alias));

/* 出厂默认值由系统定义并常驻 Flash，不依赖 Root 的装载、退出或共享 RAM 生命周期。 */
static const SystemSettings DefaultSettings __attribute__((section(".rodata.DefaultSettings"))) = {
    .volume = 2U,
    .contrast = 0xCFU,
};

// ============================================================================
// Root 存档解析，负责检查格式与音量范围，成功后才更新调用方的设置对象。
// ============================================================================
// 全零槽位及原 SysTick demo 存档均不匹配格式标识，由调用方保留出厂默认值。
static uint8_t readRootSettings(const AppData *appData, SystemSettings *settings)
{
    RootAppData record;
    memcpy(&record, appData->data, sizeof(record));
    if (record.magic != ROOT_APP_DATA_MAGIC || record.settings.volume > 5U) return 0U;
    *settings = record.settings;
    return 1U;
}

// ============================================================================
// 时基中断回调，负责检查当前 App 时间片，不在中断里执行应用业务。
// ============================================================================
static void onTick5ms(void *context, uint32_t now)
{
    (void)now;
    APPManager *self = context;
    BSP_AppGuard_Check(&self->runtime.guard);
}

// ============================================================================
// App 统一调用入口，负责保存管理器现场、启动 5ms 软件看门狗并执行 App 回调。
// ============================================================================
// entry 引用管理器的适配函数，BSP_AppGuard_Run 调用 entry(self)，再由适配函数分发：
// initializeApp -> 当前 AppOps.init()，进入应用时调用。
// serviceApp    -> 本轮输入回调及 AppOps.service(elapsedTicks)，每轮主循环调用。
// exitApp       -> 当前 AppOps.exit()，正常切出且应用提供 exit 时调用。
// init、exit 每次各有独立的 5ms 预算；serviceApp 内的一轮输入与 service 共用一次预算。
//
// 1. BSP_AppGuard_Run 先将管理器的栈指针、返回地址和寄存器现场保存到 runtime.guard，
//    再由 Begin 记录起始时间、开启看门狗检查，最后调用 entry(self) 执行上述 App 业务。
//    正常归还时由 End 停止计时并复查耗时，未超时则恢复管理器现场并返回 0。
//    超时由 SysTick 检查、Pause 进入前检查或 End 复查判定；强退路径丢弃 App 调用栈，
//    恢复管理器现场后返回 1；中断可执行时，App 即使一直不返回，也能由 SysTick 接管后归还。
//    OSI 的 loadAppData/saveAppData_Block 期间暂停计时，恢复后继续使用本轮剩余预算。
// 2. 将超时结果写入 timedOut；超时统一将 runtime.status 设为 OS_ERROR。
// 3. 向调用方返回超时标志；调用方负责执行 recoverTimeout，跳过旧 App 的 exit 并重启 0 号 App。
// 返回值仅表示是否超时；init/exit 的 OS_RESULT 由适配函数写入 runtime.status，service 没有返回结果。
// 仅允许在管理器主循环中串行调用，App 回调不得重入本入口。
static uint8_t runApp(APPManager *self, void (*entry)(void *context))
{
    // 1. 保存现场、拉起看门狗并调用 entry；正常归还和超时强退均通过 Run 的返回值收尾。
    self->runtime.timedOut = (uint8_t)BSP_AppGuard_Run(&self->runtime.guard, entry, self);
    // 2. 未超时时保留适配函数写入的业务结果，超时时统一记录 OS_ERROR。
    if (self->runtime.timedOut != 0U) self->runtime.status = OS_ERROR;
    // 3. 这里只归还超时标志，回到管理器调用方后再执行强退恢复。
    return self->runtime.timedOut;
}

// ============================================================================
// 初始化适配，负责在受保护的调用边界内保存 App 初始化返回值。
// ============================================================================
static void initializeApp(void *context)
{
    APPManager *self = context;
    self->runtime.status = self->runtime.current->ops.init();
}

// ============================================================================
// 退出适配，负责在受保护的调用边界内保存 App 退出返回值。
// ============================================================================
static void exitApp(void *context)
{
    APPManager *self = context;
    self->runtime.status = self->runtime.current->ops.exit();
}

// ============================================================================
// 应用槽位定位，负责从管理器的注册表取得指定应用唯一的存储序号。
// ============================================================================
// 应用为空、注册表不可用或超过 10 项时，返回槽位数量作为无效序号。
static uint8_t appIndex(const APPManager *self, const AppDescriptor *app)
{
    if (app == NULL || self->apps == NULL ||
        self->appCount > USER_DATA_APP_COUNT) return USER_DATA_APP_COUNT;

    for (uint8_t index = 0U; index < self->appCount; ++index) {
        if (self->apps[index] == app) return index;
    }
    return USER_DATA_APP_COUNT;
}

// ============================================================================
// 应用描述检查，负责在初始化时核对回调和运行数据镜像的静态约定。
// ============================================================================
// 工作区已经由 Init 核对；镜像容量和对齐必须允许后续使用 32 位字搬运。
static uint8_t validApp(const APPManager *self, const AppDescriptor *app)
{
    if (app == NULL || app->name == NULL || app->Logo == NULL || app->image == NULL ||
        app->ops.init == NULL || app->ops.service == NULL) return 0U;

    const AppImage *image = app->image;
    if (image->dataSize > image->ramSize || image->ramSize > self->workspace.size ||
        (image->dataSize & 3U) != 0U || (image->ramSize & 3U) != 0U) return 0U;

    if (image->dataSize != 0U) {
        uintptr_t source = (uintptr_t)image->dataLoad;
        uintptr_t base = (uintptr_t)self->workspace.base;
        if (source == 0U || (source & 3U) != 0U ||
            source > UINTPTR_MAX - image->dataSize) return 0U;
        // 初始化镜像必须独立于共享区，避免装载时覆盖尚未读取的源数据。
        if (source < base + self->workspace.size &&
            source + image->dataSize > base) return 0U;
    }
    return 1U;
}

// ============================================================================
// 输入重置，负责丢弃旧应用积累的旋转和手势，并屏蔽跨应用的按住状态。
// ============================================================================
static void resetInput(APPManager *self)
{
    EC11Input input;
    EC11_Read(self->devices.encoder, &input);
    self->input = (APPManagerInputState){
        .raw = input.buttonDown,
        .stable = input.buttonDown,
        .waitingRelease = input.buttonDown,
        .changedAt = *self->devices.tick5ms,
    };
}

// ============================================================================
// 应用装载和启动，负责准备共享区、绑定应用上下文并调用其初始化入口。
// ============================================================================
// 1. 按字复制初值并清零剩余静态数据；2. 绑定 tp 和当前应用；3. 初始化并处理失败收尾。
static OS_RESULT startApp(APPManager *self, const AppDescriptor *app)
{
    self->runtime.phase = APP_MANAGER_SWITCHING;
    const AppImage *image = app->image;
    APPManagerWord *destination = (APPManagerWord *)self->workspace.base;
    const APPManagerWord *source = (const APPManagerWord *)image->dataLoad;
    uint32_t dataWords = image->dataSize / sizeof(APPManagerWord);
    uint32_t totalWords = image->ramSize / sizeof(APPManagerWord);

    // 1. 镜像和工作区已通过静态检查，仅对当前应用声明的 RAM 范围进行装载。
    for (uint32_t word = 0U; word < dataWords; ++word) destination[word] = source[word];
    for (uint32_t word = dataWords; word < totalWords; ++word) destination[word] = 0U;

    // 2. 所有应用共用同一基址；系统和中断保留 tp，App 库负责按约定生成寻址代码。
    __asm__ volatile ("mv tp, %0" :: "r" (self->workspace.base) : "memory");
    self->runtime.current = app;
    resetInput(self);
    oled_setContrast(self->devices.display, self->settings.contrast);
    oled_clearBuffer(self->devices.display);
    oled_Flush(self->devices.display);

    // 3. 当前应用在 init 前已绑定，其 AppData 调用仍定位本应用的槽位。
    (void)runApp(self, initializeApp);
    OS_RESULT result = self->runtime.status;
    if (result == OS_ACCEPT) {
        self->runtime.phase = APP_MANAGER_RUNNING;
    } else {
        // 旧运行区已被复用，启动失败后进入空闲，不恢复旧应用的失效状态。
        Buzzer_Stop(self->devices.buzzer);
        self->runtime.current = NULL;
        self->runtime.phase = APP_MANAGER_IDLE;
        oled_clearBuffer(self->devices.display);
        oled_Flush(self->devices.display);
    }
    resetInput(self);
    self->runtime.lastTick5ms = *self->devices.tick5ms;
    return result;
}

// ============================================================================
// 超时强退，负责丢弃当前 App 及切换请求，跳过 exit 并重新装载 0 号应用。
// ============================================================================
// 只尝试一次恢复；0 号应用再次启动超时或拒绝启动时保持空闲，避免恢复递归。
static void recoverTimeout(APPManager *self)
{
    if (self->runtime.timedOut == 0U) return;
    self->runtime.timedOut = 0U;
    self->runtime.pending = NULL;
    self->runtime.current = NULL;
    self->runtime.phase = APP_MANAGER_IDLE;
    Buzzer_Stop(self->devices.buzzer);
    if (self->appCount != 0U) (void)startApp(self, self->apps[0]);
    self->runtime.timedOut = 0U;
    self->runtime.status = OS_ERROR;
}

// ============================================================================
// 待处理切换，负责等旧应用同意退出后再复用工作区并启动目标。
// ============================================================================
// 退出拒绝或失败时保持原应用和工作区；退出成功后目标启动失败则进入空闲。
static void switchPending(APPManager *self)
{
    const AppDescriptor *target = self->runtime.pending;
    const AppDescriptor *current = self->runtime.current;
    self->runtime.phase = APP_MANAGER_SWITCHING;
    if (current != NULL && current->ops.exit != NULL) {
        if (runApp(self, exitApp) != 0U) return;
        OS_RESULT result = self->runtime.status;
        if (result != OS_ACCEPT) {
            self->runtime.pending = NULL;
            self->runtime.phase = APP_MANAGER_RUNNING;
            self->runtime.status = result;
            return;
        }
    }

    self->runtime.pending = NULL;
    Buzzer_Stop(self->devices.buzzer);
    self->runtime.current = NULL;
    self->runtime.status = startApp(self, target);
}

// ============================================================================
// 按键识别，负责消抖、区分边沿与手势，并分发给当前应用的独立回调。
// ============================================================================
// 1. 记录原始变化；2. 处理确认后的按下和释放；3. 判定长按和单击超时。
static void sampleButton(APPManager *self, const AppInputCallbacks *callbacks,
                         uint8_t down, uint32_t now)
{
    APPManagerInputState *button = &self->input;
    down = down != 0U;
    // 1. 电平必须持续稳定 4 个 5ms 节拍才能改变确认状态。
    if (down != button->raw) {
        button->raw = down;
        button->changedAt = now;
    }

    // 2. 边沿和手势分别分发；初始化或切换时按住的旧按钮只用于解除屏蔽。
    if (button->raw != button->stable && now - button->changedAt >= BUTTON_DEBOUNCE_TICKS) {
        button->stable = button->raw;
        if (button->waitingRelease) {
            if (!button->stable) button->waitingRelease = 0U;
            return;
        }
        if (button->stable) {
            button->pressedAt = now;
            button->consumed = 0U;
            // 第二次确认按下已超过窗口时，先完成上一轮单击。
            if (button->clickPending && now - button->releasedAt > BUTTON_DOUBLE_TICKS) {
                button->clickPending = 0U;
                if (callbacks->onClick != NULL) callbacks->onClick();
            }
            button->secondPress = button->clickPending;
            if (callbacks->onPressed != NULL) callbacks->onPressed();
        } else {
            // 周期回调曾延迟时，按最后一次原始释放时间补判已经达到阈值的长按。
            if (!button->consumed && button->changedAt - button->pressedAt >= BUTTON_LONG_TICKS) {
                button->consumed = 1U;
                button->clickPending = button->secondPress = 0U;
                if (callbacks->onLongPress != NULL) callbacks->onLongPress();
            }
            if (callbacks->onReleased != NULL) callbacks->onReleased();
            if (!button->consumed) {
                if (button->secondPress) {
                    button->clickPending = 0U;
                    if (callbacks->onDoubleClick != NULL) callbacks->onDoubleClick();
                } else {
                    button->clickPending = 1U;
                    button->releasedAt = now;
                }
            }
            button->secondPress = 0U;
        }
    }

    // 3. 长按只上报一次；第二次按下已经确认时，等待其释放或长按，不提前上报单击。
    if (button->waitingRelease) return;
    if (button->stable && button->raw && !button->consumed &&
        now - button->pressedAt >= BUTTON_LONG_TICKS) {
        button->consumed = 1U;
        button->clickPending = button->secondPress = 0U;
        if (callbacks->onLongPress != NULL) callbacks->onLongPress();
    }
    if (button->clickPending && !button->secondPress &&
        now - button->releasedAt >= BUTTON_DOUBLE_TICKS) {
        button->clickPending = 0U;
        if (callbacks->onClick != NULL) callbacks->onClick();
    }
}

// ============================================================================
// 一轮应用分发，负责按节拍识别输入，并在每轮主循环分发 service 时间片。
// ============================================================================
// 一轮输入和 service 共用调用边界，elapsed 为零时仅跳过输入采样。
static void serviceApp(void *context)
{
    APPManager *self = context;
    uint32_t now = *self->devices.tick5ms;
    uint32_t elapsed = now - self->runtime.lastTick5ms;
    self->runtime.lastTick5ms = now;
    const AppDescriptor *app = self->runtime.current;
    if (elapsed != 0U) {
        EC11Input input;
        BSP_AppGuard_Pause(&self->runtime.guard);
        EC11_Read(self->devices.encoder, &input);
        BSP_AppGuard_Resume(&self->runtime.guard);
        if (input.forwardSteps != 0U && app->input.onForward != NULL)
            app->input.onForward(input.forwardSteps);
        if (input.reverseSteps != 0U && app->input.onReverse != NULL)
            app->input.onReverse(input.reverseSteps);
        sampleButton(self, &app->input, input.buttonDown, now);
    }
    app->ops.service(elapsed);
}

// ============================================================================
// 管理器初始化，负责核对静态依赖和应用镜像，读取存档并启动注册表首项。
// ============================================================================
// 1. 检查依赖、容量和注册表；2. 检查并读取完整 UserData；3. 重置输入并启动首个应用或进入空闲。
OS_RESULT APPManager_Init(APPManager *self)
{
    if (self == NULL) return OS_REJECT;
    if (self->runtime.phase != APP_MANAGER_UNINITIALIZED) return OS_REJECT;
    // 1. 组件初始化由入口完成，此处只检查静态引用、应用区和回调约定。
    if (self->devices.display == NULL || self->devices.encoder == NULL ||
        self->devices.buzzer == NULL || self->devices.configManager == NULL ||
        self->devices.tick5ms == NULL || self->workspace.base == NULL ||
        self->workspace.size == 0U || ((uintptr_t)self->workspace.base & 3U) != 0U ||
        (self->workspace.size & 3U) != 0U ||
        self->workspace.size > UINTPTR_MAX - (uintptr_t)self->workspace.base ||
        self->appCount > USER_DATA_APP_COUNT ||
        (self->appCount != 0U && self->apps == NULL)) {
        self->runtime.status = OS_REJECT;
        return OS_REJECT;
    }
    for (uint8_t index = 0U; index < self->appCount; ++index) {
        if (!validApp(self, self->apps[index])) {
            self->runtime.status = OS_REJECT;
            return OS_REJECT;
        }
        for (uint8_t previous = 0U; previous < index; ++previous) {
            if (self->apps[previous] == self->apps[index]) {
                self->runtime.status = OS_REJECT;
                return OS_REJECT;
            }
        }
    }

    // 2. 清理存储组件允许清理的异常页；没有有效记录时保留全零的槽位容器。
    self->runtime = (APPManagerRuntime){.phase = APP_MANAGER_SWITCHING};
    Buzzer_Stop(self->devices.buzzer);
    ConfigStatus checked = ConfigManager_Check(self->devices.configManager);
    if (checked != CONFIG_OK && checked != CONFIG_CHECK_ERROR) {
        self->runtime.phase = APP_MANAGER_UNINITIALIZED;
        self->runtime.status = checked == CONFIG_INVALID_ARGUMENT ? OS_REJECT : OS_ERROR;
        return self->runtime.status;
    }
    const UserData *stored = getUserData(self->devices.configManager);
    ConfigStatus readStatus = self->devices.configManager->status;
    if (readStatus != CONFIG_OK && readStatus != CONFIG_NOT_FOUND) {
        self->runtime.phase = APP_MANAGER_UNINITIALIZED;
        self->runtime.status = OS_ERROR;
        return OS_ERROR;
    }
    self->userData = *stored;

    // 默认值常驻在管理器；Root 尚未启动就能解析其 0 号存档，零音量与零对比度均合法。
    self->settings = DefaultSettings;
    (void)readRootSettings(&self->userData.appData[0], &self->settings);

    // 3. 空表不构造虚假应用，系统仍可周期推进显示和蜂鸣器。
    resetInput(self);
    self->runtime.phase = APP_MANAGER_IDLE;
    self->runtime.lastTick5ms = *self->devices.tick5ms;
    self->runtime.status = OS_ACCEPT;
    BSP_ClockTick5ms_Bind(onTick5ms, self);
    if (self->appCount != 0U) self->runtime.status = startApp(self, self->apps[0]);
    recoverTimeout(self);
    return self->runtime.status;
}

// ============================================================================
// 管理器周期服务，负责推进常驻设备、分发输入和周期回调，并在安全点切换应用。
// ============================================================================
// 1. 每轮推进 OLED 和蜂鸣器；2. 接纳待处理切换；3. 每轮分发应用；4. 处理超时或安全切换。
void APPManager_Service(APPManager *self)
{
    if (self == NULL || (self->runtime.phase != APP_MANAGER_IDLE &&
        self->runtime.phase != APP_MANAGER_RUNNING)) return;
    // 1. OLED DMA 推进不等待业务节拍；空闲及应用启动失败时也持续维护设备。
    OLED_Service(self->devices.display);
    Buzzer_Service(self->devices.buzzer, *self->devices.tick5ms);

    // 2. 主循环在应用回调之外提交的请求无需等待下一个业务节拍。
    if (self->runtime.pending != NULL) {
        const AppDescriptor *previous = self->runtime.current;
        switchPending(self);
        if (self->runtime.timedOut != 0U) {
            recoverTimeout(self);
            return;
        }
        if (self->runtime.current != previous || self->runtime.phase != APP_MANAGER_RUNNING) return;
        // 旧应用拒绝退出时继续其正常调度，避免丢失本轮经过时间。
    }

    if (self->runtime.phase != APP_MANAGER_RUNNING) return;
    // 3. 不再等待新节拍；无新节拍时，service 仍获得 elapsedTicks=0 的一次调用。
    if (runApp(self, serviceApp) != 0U) {
        recoverTimeout(self);
        return;
    }

    // 4. 正常切换等本轮回调归还；退出或目标初始化超时也通过同一强退路径收尾。
    if (self->runtime.pending != NULL) switchPending(self);
    recoverTimeout(self);
}

// ============================================================================
// 应用切换请求，负责核对目标并记录请求，保持当前回调期间的运行区有效。
// ============================================================================
OS_RESULT APPManager_RequestSwitch(APPManager *self, const AppDescriptor *target)
{
    if (self == NULL || (self->runtime.phase != APP_MANAGER_IDLE &&
        self->runtime.phase != APP_MANAGER_RUNNING) || self->runtime.pending != NULL ||
        appIndex(self, target) == USER_DATA_APP_COUNT) return OS_REJECT;
    if (target == self->runtime.current) return OS_ACCEPT;
    self->runtime.pending = target;
    return OS_ACCEPT;
}

// ============================================================================
// 应用数据读取，负责读取完整 UserData，并仅向当前应用复制自己的 AppData。
// ============================================================================
// 1. 定位当前应用；2. 读取并检查整块数据；3. 更新管理器快照并复制当前槽位。
OS_RESULT APPManager_LoadAppData(APPManager *self, AppData *appData)
{
    // 1. 应用不能指定序号，当前应用未注册时不访问 Flash。
    uint8_t index = appIndex(self, self->runtime.current);
    if (index == USER_DATA_APP_COUNT) return OS_REJECT;

    // 2. 返回地址仅借用到下一次读取，失败时不更新调用方对象。
    ConfigManager *storage = self->devices.configManager;
    const UserData *stored = getUserData(storage);
    if (storage->status == CONFIG_NOT_FOUND) return OS_REJECT;
    if (storage->status != CONFIG_OK) return OS_ERROR;

    // 3. 整块快照仅由管理器持有，应用只接收自己槽位的 16 字节副本。
    self->userData = *stored;
    *appData = self->userData.appData[index];
    return OS_ACCEPT;
}

// ============================================================================
// 应用数据保存，负责合并当前应用槽位，再分发给 ConfigManager 整块提交。
// ============================================================================
// 1. 定位应用并检查 Root 格式；2. 读取最新整块数据；3. 有变化才提交，成功后更新 Root 默认值。
OS_RESULT APPManager_SaveAppData_Block(APPManager *self, const AppData *appData)
{
    // 1. 先复制 16 字节提交值，后续更新管理器快照不影响本次借用的数据。
    uint8_t index = appIndex(self, self->runtime.current);
    if (index == USER_DATA_APP_COUNT) return OS_REJECT;
    const AppData incoming = *appData;
    SystemSettings settings = self->settings;
    if (index == 0U && readRootSettings(&incoming, &settings) == 0U) return OS_REJECT;

    // 2. 每次保存都读取最新整块数据，保留其他应用已经写入的全部槽位。
    ConfigManager *storage = self->devices.configManager;
    const UserData *stored = getUserData(storage);
    ConfigStatus readStatus = storage->status;
    if (readStatus != CONFIG_OK && readStatus != CONFIG_NOT_FOUND) return OS_ERROR;
    self->userData = *stored;
    // 3. 无记录或槽位变化时才提交；失败也不更新系统默认值。
    if (readStatus != CONFIG_OK ||
        memcmp(&self->userData.appData[index], &incoming, sizeof(incoming)) != 0) {
        self->userData.appData[index] = incoming;
        if (ConfigManager_Save_Block(storage, &self->userData) != CONFIG_OK) {
            // Save_Block 不覆盖读取结果区，失败时恢复上一份完整快照。
            self->userData = *stored;
            return OS_ERROR;
        }
    }
    if (index == 0U) {
        self->settings = settings;
        oled_setContrast(self->devices.display, settings.contrast);
    }
    return OS_ACCEPT;
}

/* 链接脚本导出的应用区起点和绝对容量符号，仅取链接值，不读取容量符号地址。 */
extern uint8_t __app_ram_start[];
extern uint8_t __app_ram_size[];

/* 固定序号：0 Root、1 番茄钟、2 恐龙、3 打飞机、4 SysTick demo；序号同时对应存档槽位。 */
static const AppDescriptor *const AppTable[] __attribute__((section(".rodata.AppTable"))) = {
    &g_RootApp,
    &g_PomodoroApp,
    &g_DinoApp,
    &g_FlightApp,
    &g_SysTickApp,
};

_Static_assert(sizeof(AppTable) / sizeof(AppTable[0]) <= USER_DATA_APP_COUNT,
               "Registered apps exceed user data slots");

/* 唯一管理器静态引用板载组件、应用注册表和 3KiB 应用区。 */
APPManager g_APPManager = {
    .devices = {
        .display = &g_OLED,
        .encoder = &g_EC11,
        .buzzer = &g_Buzzer,
        .configManager = &g_ConfigManager,
        .tick5ms = &ClockTick5ms,
    },
    .apps = AppTable,
    .appCount = sizeof(AppTable) / sizeof(AppTable[0]),
    .workspace = {
        .base = __app_ram_start,
        .size = (uint32_t)(uintptr_t)__app_ram_size,
    },
};

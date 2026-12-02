#include "pomodoro.h"
#include "display.h"
#include "BSP/clocktick.h"
#include "App/Config/Preferences.h"
#include "Component/InternalFlash/InternalFlash_ch32.h"
#include <string.h>

/* 所有业务时长均以 5 ms 节拍计数，亮度表仅由编译期档位决定。 */
enum { ALERT_DURATION_TICKS = 120, NOTICE_DURATION_TICKS = 400, STARTUP_SOUND_TICKS = 6 };
static const uint8_t ContrastLevels[] = {0, 16, 48, 96, 160, 255};

// ============================================================================
// 提示音统一入口，负责依据本应用的静音和音量配置启动限时播放。
// ============================================================================
// 1. 静音时跳过播放；2. 读取本应用引用的当前时基，分发给蜂鸣器启动指定时长。
// 所有业务提示音必须通过此入口，durationTicks 使用 5ms 节拍。
static void playSound(Pomodoro *const app, uint32_t durationTicks)
{
    // 1. 静音策略仅由业务层决定，蜂鸣器组件只接收音量和时长。
    if (app->prefs.sound.muted) return;
    // 2. 音量和时基均从本应用取得，调用者仅指定本次播放时长。
    Buzzer_Play(app->devices.buzzer, app->prefs.sound.volume,
                *app->devices.tick5ms, durationTicks);
}

// ============================================================================
// 配置加载，负责主动读取 Flash、完成业务校验并更新本应用持有的配置。
// ============================================================================
// 静态绑定检查通过后调用；读取失败或参数越界时，保留调用前的 RAM 配置。
static void loadPreferences(Pomodoro *const app)
{
    ConfigManager *manager = app->devices.configManager;
    const Preferences *prefs = getUserConfig(manager);
    if (manager->status != CONFIG_OK || !Pomodoro_ValidatePreferences(prefs)) return;
    // 结果仅借用到下次读取，当前立即复制，不在业务实例中保留该指针。
    app->prefs = *prefs;
}

// ============================================================================
// 配置合并保存，负责在用户完成整页配置时跳过未变化内容，并保存、重读全部配置。
// ============================================================================
// 1. 读取 Flash 配置作为比较基准，无有效配置时采用默认值；2. 有变化才保存；3. 成功后重读。
// 仅由退出预设编辑或退出整个设置页的业务调用，单项确认和旋转均不触发写入。
static void savePreferences(Pomodoro *const app)
{
    ConfigManager *manager = app->devices.configManager;
    if (manager->status == CONFIG_INVALID_ARGUMENT) return;
    // 1. 比较基准仅在本次调用借用，不新增脏标志或长期配置副本。
    const Preferences *stored = getUserConfig(manager);
    if (manager->status != CONFIG_OK || !Pomodoro_ValidatePreferences(stored))
        stored = &DefaultPreferences;
    if (memcmp(stored, &app->prefs, sizeof(app->prefs)) == 0) return;
    // 2. 一次提交完整配置；失败时保留 RAM 中的修改，管理器维护失败状态。
    if (ConfigManager_Save_Block(manager, &app->prefs) != CONFIG_OK) return;
    // 3. 保存成功后由业务主动重读；调用者随后负责刷新外设和画面。
    loadPreferences(app);
}

static void refreshDisplay(Pomodoro *const app)
{
    // 编辑亮度时读取暂存值，实现原有即时预览；其余页面读取已确认配置。
    uint8_t brightness = app->navigation.page == EDIT_SETTING &&
                         app->navigation.selectedSetting == BRIGHTNESS ?
                         app->navigation.editor.value : app->prefs.display.brightness;
    oled_setContrast(app->devices.display, ContrastLevels[brightness]);
    Pomodoro_Draw(app);
}

// ============================================================================
// 应用初始化，负责读取配置、清理业务状态并提交首帧和上电提示音。
// ============================================================================
// 1. 停止旧声音并检查、读取配置；2. 重置业务状态并丢弃旧输入；3. 绘图并在未静音时启动 30ms 提示音。
void Pomodoro_Init(Pomodoro *const app)
{
    // 1. 全零、旧版本、CRC 错误或业务范围错误均保留默认配置，不在上电时主动写默认页。
    Buzzer_Stop(app->devices.buzzer);
    app->prefs = DefaultPreferences;
    if (ConfigManager_Check(app->devices.configManager) != CONFIG_INVALID_ARGUMENT)
        loadPreferences(app);
    // 2. 只重置本应用持有的运行状态，静态绑定的设备引用保持有效。
    app->navigation = (NavigationState){.page = HOME};
    app->countdown = (CountdownState){0};
    app->service.notice = (NoticeState){0};
    // 丢弃启动阶段积累的事件，开机已按住的按钮必须释放后才产生手势。
    EC11Input input;
    EC11_Read(app->devices.encoder, &input);
    app->button = (Button){
        .raw = input.buttonDown,
        .stable = input.buttonDown,
        .consumed = input.buttonDown,
    };
    // 3. Flash 访问已恢复原时钟和中断，首帧与 6 个 5ms 节拍的上电提示由周期服务推进。
    app->service.lastTick = *app->devices.tick5ms;
    refreshDisplay(app);
    // 上电提示与其他提示音共用业务入口，统一遵守静音和音量配置。
    playSound(app, STARTUP_SOUND_TICKS);
}

// ============================================================================
// 应用周期服务，负责推进设备和业务状态，并在内容变化时刷新界面。
// ============================================================================
// 1. 推进显示；2. 推进蜂鸣器和倒计时；3. 维护到时提示；4. 分发输入并按配置完成节点合并保存；5. 按需绘图。
// 第 1 项每次调用均执行，第 2～5 项仅在 5 ms 时基变化后执行。
void Pomodoro_Service(Pomodoro *const app)
{
    // 1. 分发给显示组件推进 DMA，避免显示吞吐受业务节拍限制。
    OLED_Service(app->devices.display);
    uint32_t now = *app->devices.tick5ms;
    // 无符号差值来自同一时基，允许跨 uint32_t 回绕计算经过时间。
    uint32_t elapsed = now - app->service.lastTick;
    if (elapsed == 0U) return;
    app->service.lastTick = now;

    // 2. 分发给蜂鸣器和计时业务，保存变化前的秒数供绘图判断。
    Buzzer_Service(app->devices.buzzer, now);
    uint32_t oldSeconds = Pomodoro_SecondsRemaining(app);
    uint8_t expired = Pomodoro_AdvanceTimer(app, elapsed);
    // 3. 阶段结束时启动提示；静音仅影响声音，不影响画面提示。
    if (expired) {
        app->service.notice.startedAt = now;
        app->service.notice.visible = 1U;
        playSound(app, ALERT_DURATION_TICKS);
    }
    uint8_t clearNotice = app->service.notice.visible &&
                         now - app->service.notice.startedAt >= NOTICE_DURATION_TICKS;
    if (clearNotice) app->service.notice.visible = 0U;

    // 4. 分发给编码器取走输入，再由按键业务识别单击、双击和长按。
    EC11Input input;
    EC11_Read(app->devices.encoder, &input);
    Gesture gesture = Pomodoro_SampleButton(&app->button, input.buttonDown, now);
    if (input.rotation != 0) Pomodoro_Turn(app, input.rotation);
    if (gesture != NO_CLICK) {
        // 旧页面仅用于本次导航判断；整个设置页或预设编辑退出到首页才完成一次配置操作。
        Page previousPage = app->navigation.page;
        app->service.notice.visible = 0U;
        Pomodoro_Press(app, gesture);
        if (app->navigation.page == HOME && (previousPage == EDIT_PRESET || previousPage == SETTINGS))
            savePreferences(app);
    }
    // 5. 输入、阶段、提示或剩余秒数变化时，统一提交完整后台画面。
    if (input.rotation != 0 || gesture != NO_CLICK || expired || clearNotice ||
        Pomodoro_SecondsRemaining(app) != oldSeconds) refreshDisplay(app);
}

/* 应用实例静态持有全部业务状态，仅通过依赖表引用外部组件与时基。 */
Pomodoro g_Pomodoro = {
    .devices = {
        .display = &g_OLED,
        .encoder = &g_EC11,
        .buzzer = &g_Buzzer,
        .configManager = &g_ConfigManager,
        .tick5ms = &ClockTick5ms,
    },
};

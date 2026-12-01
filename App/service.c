#include "pomodoro.h"
#include "display.h"
#include "BSP/clocktick.h"

/* 所有业务时长均以 5 ms 节拍计数，亮度表仅由编译期档位决定。 */
enum { ALERT_DURATION_TICKS = 120, NOTICE_DURATION_TICKS = 400 };
static const uint8_t ContrastLevels[] = {0, 16, 48, 96, 160, 255};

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
// 应用初始化，负责恢复默认配置、清理业务状态并提交首帧。
// ============================================================================
// 1. 重置配置与计时状态；2. 停止蜂鸣器并丢弃旧输入；3. 记录时基并绘图。
void Pomodoro_Init(Pomodoro *const app)
{
    // 1. 只重置本应用持有的运行状态，静态绑定的设备引用保持有效。
    app->prefs = DefaultPreferences;
    app->navigation = (NavigationState){.page = HOME};
    app->countdown = (CountdownState){0};
    app->service.notice = (NoticeState){0};
    // 2. 丢弃启动阶段积累的事件，开机已按住的按钮必须释放后才产生手势。
    Buzzer_Stop(app->devices.buzzer);
    EC11Input input;
    EC11_Read(app->devices.encoder, &input);
    app->button = (Button){
        .raw = input.buttonDown,
        .stable = input.buttonDown,
        .consumed = input.buttonDown,
    };
    // 3. 以当前时基作为业务起点，首帧由正常周期服务异步发送。
    app->service.lastTick = *app->devices.tick5ms;
    refreshDisplay(app);
}

// ============================================================================
// 应用周期服务，负责推进设备和业务状态，并在内容变化时刷新界面。
// ============================================================================
// 1. 推进显示；2. 推进蜂鸣器和倒计时；3. 维护到时提示；4. 分发输入；5. 按需绘图。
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
        if (!app->prefs.sound.muted)
            Buzzer_Play(app->devices.buzzer, app->prefs.sound.volume, now, ALERT_DURATION_TICKS);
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
        app->service.notice.visible = 0U;
        Pomodoro_Press(app, gesture);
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
        .tick5ms = &ClockTick5ms,
    },
};

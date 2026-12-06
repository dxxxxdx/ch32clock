//
// Created by dxxdx on 2026/12/5.
//

#ifndef CH32CLOCK_APPMANAGER_H
#define CH32CLOCK_APPMANAGER_H

#include <stdint.h>
#include "BSP/AppGuard.h"
#include "app.h"
#include "OSInterface.h"
#include "Config/UserData.h"
#include "Component/EC11/EC11.h"
#include "Component/InternalFlash/InternalFlash.h"
#include "Component/buzzer/buzzer.h"
#include "Component/oled/oled.h"

/* 板载组件和时基独立常驻，切换应用时不得回收。 */
typedef struct {
    OLED *const display; // 引用板载显示组件及其常驻双缓冲。
    EC11 *const encoder; // 引用板载编码器组件，仅由管理器取走运行期输入。
    Buzzer *const buzzer; // 引用板载蜂鸣器组件，由管理器持续推进限时播放。
    ConfigManager *const configManager; // 引用整块用户数据存储组件，仅由管理器定位及合并应用槽位。
    const volatile uint32_t *const tick5ms; // 引用中断更新的 5 ms 时基。
} APPManagerDevices;


/* 仅引用链接脚本预留的应用区，不在管理器内另行分配同等大小的缓冲。 */
typedef struct {
    uint8_t *const base; // 引用共享应用区起点，当前应用仅在激活期间借用。
    const uint32_t size; // 共享应用区的字节容量，由静态内存布局决定。
} APPManagerWorkspace;

typedef uint8_t APPManagerPhase;
enum {
    APP_MANAGER_UNINITIALIZED = 0U,
    APP_MANAGER_IDLE,
    APP_MANAGER_RUNNING,
    APP_MANAGER_SWITCHING,
};

/* 按键输入状态常驻，切换后丢弃旧手势，已按住的按钮必须先完成释放。 */
typedef struct {
    uint8_t raw; // 最近一次采样的按下状态，仅由输入采样更新。
    uint8_t stable; // 消抖后的按下状态，仅由输入识别维护。
    uint8_t consumed; // 本次按下已产生长按的标志位，避免释放后再产生单击。
    uint8_t clickPending; // 第一次短按释放后等待双击判定的标志位。
    uint8_t secondPress; // 当前按下在双击窗口内确认的标志位。
    uint8_t waitingRelease; // 切换时已按住按钮的屏蔽标志位，稳定释放后清零。
    uint32_t changedAt; // 原始电平最近变化时的 5ms 节拍。
    uint32_t pressedAt; // 消抖确认当前按下时的 5ms 节拍。
    uint32_t releasedAt; // 第一次短按确认释放时的 5ms 节拍。
} APPManagerInputState;

typedef struct {
    const AppDescriptor *current; // 引用当前应用描述，未启动应用时为空。
    const AppDescriptor *pending; // 引用待切换应用描述，为空表示没有切换请求。
    uint32_t lastTick5ms; // 上一轮主循环的 5ms 节拍，用于输入采样及传给 App 的经过时间。
    enum OS_RESULT status; // 最近一次初始化或应用切换的结果，仅由管理器更新。
    APPManagerPhase phase; // 初始化、空闲、运行和切换阶段，仅由管理器维护。
    uint8_t timedOut; // 最近一次 App 调用超时标志位，由调用边界置位并由强退处理清零。
    BSPAppGuard guard; // 持有本轮 App 的管理器返回现场和 5ms 执行预算。
} APPManagerRuntime;

/*
 * 顶层应用管理器，持有整块用户数据和应用调度状态，负责分发输入。
 * 通过静态依赖引用板载组件、应用注册表及共享应用区。
 * 应用描述和 op 表必须常驻，应用运行数据仅在激活期间占用共享应用区。
 * 本实例及其引用必须静态分配；初始化、调度和切换请求仅在主循环串行调用。
 */
typedef struct APPManager {
    APPManagerDevices devices; // 本管理器持有的设备依赖表，引用常驻组件和时基。
    const AppDescriptor *const *const apps; // 引用只读应用注册表，数组序号对应存储槽位，已分配序号必须保持稳定。
    const uint8_t appCount; // 注册表项数
    APPManagerWorkspace workspace; // 本管理器持有的共享应用区引用及容量约定。
    UserData userData; // 本管理器持有的完整 160B 用户数据，仅由槽位读写接口更新。
    SystemSettings settings; // 本管理器常驻持有的默认音量和对比度，启动读取 Root 存档，保存成功后更新。
    APPManagerInputState input; // 本管理器持有的按键消抖和手势识别状态。
    APPManagerRuntime runtime; // 本管理器持有的当前应用、切换请求及调度状态。
} APPManager;

extern APPManager g_APPManager;

/* 板级和组件初始化完成、静态依赖绑定后调用一次；读取 0 号 Root 存档中的默认设置，再启动 Root。
 * 无有效 Root 存档时使用 APPManager 内定义的出厂默认值，不能引用 Root 的共享运行区。
 * 空注册表允许初始化成功并进入空闲状态；应用启动失败时也进入空闲状态，保留失败结果。 */
OS_RESULT APPManager_Init(APPManager *self);

/* 完成初始化后持续调用；每轮推进常驻设备和 App service，仅输入识别等待新 5ms 节拍。
 * 本轮输入与 service 共用 5ms 预算；init、exit 各有独立预算，仅 OSI 存档读写暂停计时。
 * 超时跳过 exit 并重启 0 号应用；0 号应用再次启动超时则进入空闲，保留 OS_ERROR。
 * 接管依赖 SysTick 中断可执行；禁止 App 关中断、改写 mscratch 或重入 Init/Service。 */
void APPManager_Service(APPManager *self);

/* target 必须指向注册表中的应用；已有待处理请求时返回 OS_REJECT。
 * 仅记录请求，Service 在当前输入批次和周期回调返回后退出旧应用、复用工作区并启动目标。
 * 初始化、退出回调期间拒绝新请求；目标启动失败后进入空闲状态，可重新请求启动。 */
OS_RESULT APPManager_RequestSwitch(APPManager *self, const AppDescriptor *target);

/* ConfigManager_Check 必须已完成，当前应用必须位于不超过 10 项的注册表中。
 * appData 必须指向调用方持有的 16B 对象；无当前应用或无有效记录时返回 OS_REJECT。
 * 成功时仅复制当前应用槽位，拒绝或出错时保留调用方原值。 */
OS_RESULT APPManager_LoadAppData(APPManager *self, AppData *appData);

/* 仅在本次调用期间借用 appData；读取最新 UserData 后只替换当前应用槽位。
 * 已有记录且槽位未变化时跳过写入；保存失败时保留上一份完整用户数据及系统默认值。
 * 0 号槽位必须为有效 RootAppData，成功后更新常驻默认值并应用默认对比度。 */
OS_RESULT APPManager_SaveAppData_Block(APPManager *self, const AppData *appData);

#endif //CH32CLOCK_APPMANAGER_H

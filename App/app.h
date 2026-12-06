//
// Created by dxxdx on 2026/12/5.
//

#ifndef CH32CLOCK_APP_H
#define CH32CLOCK_APP_H

#include <stdint.h>
#include "OSInterface.h"

/*
 * 应用运行数据的加载描述常驻 Flash，可按运行状态结构的 sizeof 或最终链接结果声明布局。
 * 初始化数据从共享应用区起点排列，其后为零初始化区；两个尺寸均包含链接对齐填充并按 4 字节对齐。
 * 加载器复制前 dataSize 字节，再清零至 ramSize；必须满足 dataSize <= ramSize <= workspace.size。
 * 加载时将 tp 绑定到共享区起点；App 库的实际寻址方式必须由其编译和链接规则保证，系统保留 tp。
 * 此处描述运行 RAM，持久化的 16B AppData 仍通过 OSI 单独读写。
 */
typedef struct {
    const uint8_t *dataLoad; // 引用 Flash 中的初始化数据镜像，dataSize 为零时可为空。
    uint32_t dataSize; // 初始化数据镜像的字节数，由链接结果决定。
    uint32_t ramSize; // 应用全部静态运行数据的字节数，包含初始化数据、BSS 和对齐填充。
} AppImage;

// ============================================================================
// 应用运行区借用，负责读取管理器已绑定的 tp 基址，仅在当前 App 回调内调用。
// ============================================================================
// 应用使用的状态结构必须容纳于自身 AppImage.ramSize 声明的范围内。
static inline void *App_GetMemory(void)
{
    void *base;
    __asm__ volatile ("mv %0, tp" : "=r" (base));
    return base;
}

/*
 * 应用生命周期 op 表，全部回调均在 APPManager 主循环中串行执行，必须及时返回。
 * init 调用前，管理器已加载运行数据并绑定当前应用，AppData 接口据此定位当前应用槽位。
 * init 返回 OS_ACCEPT 后才分发主循环服务和输入；其他结果表示本次启动失败。
 * exit 返回 OS_ACCEPT 后才允许回收应用区；其他结果表示保留当前应用及其运行数据。
 * init、exit 及一轮输入与 service 各限 5ms，仅 OSI 存档读写暂停计时，超时强退不调用 exit。
 * 应用必须保持中断使能并保留 mscratch；超时由 5ms 中断检查，允许最多一周期的检查延迟。
 */
typedef struct {
    OS_RESULT (*init)(void); // 每次进入应用调用一次，负责加载本应用的 AppData 并准备首帧。
    void (*service)(uint32_t elapsedTicks); // 每轮主循环调用，elapsedTicks 为经过的 5ms 节拍数，允许为零。
    OS_RESULT (*exit)(void); // 切出前保存必要数据并结束本应用操作，无需收尾时可为空。
} AppOps;

/* APPManager 的输入判定沿用 20ms 消抖、300ms 双击窗口及 700ms 长按阈值。
 * 长按从消抖确认按下时开始计时；双击窗口从第一次消抖确认释放时开始计时。
 * 一次短按依次调用 onPressed、onReleased，等待双击窗口结束后再调用 onClick。 */

/*
 * App 提供的输入回调表，由 AppDescriptor 持有，APPManager 仅向当前应用分发。
 * 正反转分别分发，steps 均为正数；按键按消抖边沿及识别完成的手势分发。
 * 回调仅在管理器主循环内执行；未使用的回调可置空，由管理器跳过。
 * 正常切换等待当前回调返回；超时强退直接丢弃现场，切换均清理旧手势并等待旧按住释放。
 */
typedef struct {
    void (*onForward)(uint16_t steps); // 接收本轮正转步数，steps 非零。
    void (*onReverse)(uint16_t steps); // 接收本轮反转步数，steps 非零。
    void (*onPressed)(void); // 按下电平持续稳定 20ms 后调用一次。
    void (*onReleased)(void); // 释放电平持续稳定 20ms 后调用一次，长按后释放也会调用。
    void (*onClick)(void); // 短按释放后等待 300ms，窗口内没有第二次确认按下才调用一次。
    void (*onDoubleClick)(void); // 第一次释放后 300ms 内再次确认按下，第二次短按释放时调用，并取消单击。
    void (*onLongPress)(void); // 确认按下后持续 700ms 调用一次，取消待确认单击，本次释放不再产生单击。
} AppInputCallbacks;
/*
 * 每个应用库导出一个名称唯一的 const AppDescriptor，例如 g_SnakeApp。
 * 描述符、名称、镜像描述、代码和只读素材必须常驻 Flash，切换时仅复用运行数据区。
 * Logo、image、ops.init 和 ops.service 必须有效；未使用的退出及输入回调可以为空。
 * 应用通过 OSI 操作系统服务，内部函数和运行状态应当仅在本应用库内可见。
 */
typedef struct AppDescriptor {
    const char *name; // 引用应用显示名称，供启动菜单使用。
    const Logo *Logo; // 引用 Flash 中常驻的 32×32 单色图标。
    const AppImage *image; // 引用最终链接生成的加载描述，由管理器检查容量并装载。
    AppOps ops; // 本描述符持有的初始化、周期服务和退出操作表。
    AppInputCallbacks input; // 本描述符持有的七个输入回调，由管理器仅向当前应用分发。
} AppDescriptor;

#endif //CH32CLOCK_APP_H

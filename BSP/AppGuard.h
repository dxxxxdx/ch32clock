#ifndef CH32CLOCK_APP_GUARD_H
#define CH32CLOCK_APP_GUARD_H

/* Run 和 Abort 共用的 RV32 保存区偏移，汇编不依赖 C 编译器的栈帧布局。 */
#define APP_GUARD_SP_OFFSET 0
#define APP_GUARD_RA_OFFSET 4
#define APP_GUARD_GP_OFFSET 8
#define APP_GUARD_TP_OFFSET 12
#define APP_GUARD_S0_OFFSET 16
#define APP_GUARD_IRQ_OFFSET 64
#define APP_GUARD_SCRATCH_OFFSET 68
#define APP_GUARD_REGISTERS_BYTES 72

#ifndef __ASSEMBLER__
#include <stdint.h>
#include <stddef.h>

/* 仅由一个主循环调用持有；正在执行应用时 mscratch 引用本现场。 */
typedef struct {
    uint32_t registers[APP_GUARD_REGISTERS_BYTES / sizeof(uint32_t)]; // 持有 sp、ra、gp、tp、s0～s11、原中断状态及 mscratch。
    uint32_t startedAt; // 本轮入口的 18MHz 时间戳，由 Begin 更新。
    uint32_t excludedCycles; // 本轮已归还的受保护调用占用时间，由 Resume 更新。
    uint32_t pausedAt; // 最外层受保护调用入口时间，由 Pause 更新。
    volatile uint8_t active; // 保存现场后置一，归还现场前清零，仅在当前回调期间有效。
    volatile uint8_t pauseDepth; // 受保护调用嵌套深度，非零期间不得强退。
} BSPAppGuard;

_Static_assert(offsetof(BSPAppGuard, startedAt) == APP_GUARD_REGISTERS_BYTES,
               "App guard register layout must match assembly");

/* 主循环中保存 RV32 ABI 现场并调用 entry(context)，正常归还返回零，超时归还返回一。
 * 不可重入；App 必须保留中断使能及 mscratch，且不能破坏常驻 RAM 和系统栈。 */
uint32_t BSP_AppGuard_Run(BSPAppGuard *self, void (*entry)(void *context), void *context);

/* 仅从最低抢占优先级的 SysTick 回调调用；超时仅改写中断返回目标。
 * 必须正常返回至 mret，之后由 Abort 丢弃应用栈并归还 Run 的调用方。 */
void BSP_AppGuard_Check(BSPAppGuard *self);

/* 存档读写及管理器内部临界段成对借用保护，归还时扣除该段时间，不重新发放预算。 */
void BSP_AppGuard_Pause(BSPAppGuard *self);
void BSP_AppGuard_Resume(BSPAppGuard *self);

/* 以下三个入口仅供本 BSP 的汇编及接管路径使用，不能由 App 调用。 */
void BSP_AppGuard_Begin(BSPAppGuard *self);
uint32_t BSP_AppGuard_End(BSPAppGuard *self);
void BSP_AppGuard_Abort(void) __attribute__((noreturn));
#endif

#endif //CH32CLOCK_APP_GUARD_H

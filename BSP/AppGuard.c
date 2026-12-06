#include "AppGuard.h"
#include "clocktick.h"
#include "ch32v20x.h"

// ============================================================================
// 时间片开始，负责在汇编现场保存完成后发放一次 5ms 应用预算。
// ============================================================================
void BSP_AppGuard_Begin(BSPAppGuard *self)
{
    self->startedAt = BSP_ClockTick5ms_GetCycles();
    self->excludedCycles = 0U;
    self->pauseDepth = 0U;
    self->active = 1U;
}

// ============================================================================
// 时间片结束，负责撤销接管并补查在两个中断之间已经超时后才归还的应用。
// ============================================================================
uint32_t BSP_AppGuard_End(BSPAppGuard *self)
{
    self->active = 0U;
    uint32_t elapsed = BSP_ClockTick5ms_GetCycles() - self->startedAt - self->excludedCycles;
    return elapsed >= CLOCK_TICK5MS_CYCLES;
}

// ============================================================================
// 中断超时检查，负责在应用已耗尽 5ms 预算时改写本次中断的返回地址。
// ============================================================================
// 不在 ISR 中装载应用；先正常 mret 归还硬件中断栈，再由汇编恢复管理器现场。
void BSP_AppGuard_Check(BSPAppGuard *self)
{
    if (self->active == 0U || self->pauseDepth != 0U) return;
    uint32_t elapsed = BSP_ClockTick5ms_GetCycles() - self->startedAt - self->excludedCycles;
    if (elapsed < CLOCK_TICK5MS_CYCLES) return;
    self->active = 0U;
    // 关闭嵌套直到 mret/Abort 归还现场，避免修改返回目标后再次进入设备 ISR。
    __disable_irq();
    __asm__ volatile ("csrw mepc, %0" :: "r" ((uintptr_t)BSP_AppGuard_Abort) : "memory");
}

// ============================================================================
// 系统服务保护入口，负责冻结本轮预算，并在进入前补查应用已消耗的时间。
// ============================================================================
void BSP_AppGuard_Pause(BSPAppGuard *self)
{
    uint32_t previous = __save_irq();
    if (self->active != 0U) {
        if (self->pauseDepth == 0U) {
            uint32_t now = BSP_ClockTick5ms_GetCycles();
            if (now - self->startedAt - self->excludedCycles >= CLOCK_TICK5MS_CYCLES)
                BSP_AppGuard_Abort();
            self->pausedAt = now;
        }
        ++self->pauseDepth;
    }
    __restore_irq(previous);
}

// ============================================================================
// 系统服务保护出口，负责扣除最外层服务时间，再恢复应用的剩余预算。
// ============================================================================
void BSP_AppGuard_Resume(BSPAppGuard *self)
{
    uint32_t previous = __save_irq();
    if (self->active != 0U && self->pauseDepth != 0U) {
        if (self->pauseDepth == 1U)
            self->excludedCycles += BSP_ClockTick5ms_GetCycles() - self->pausedAt;
        --self->pauseDepth;
    }
    __restore_irq(previous);
}

#include "clocktick.h"
#include "ch32v20x.h"
#include <stddef.h>

volatile uint32_t ClockTick5ms;

/* CH32V203 的 STK 是 32 位计数器；库头文件的 CNT/CMP 却声明为 64 位。
 * 直接访问手册中的 32 位比较低位寄存器，避免额外写入保留地址。 */
#define SYSTICK_CMPLR (*(volatile uint32_t *)(uintptr_t)0xE000F010u)
#define SYSTICK_CNTLR (*(volatile uint32_t *)(uintptr_t)0xE000F008u)

/* 时基仅持有绑定关系，不访问上层管理器或应用对象。 */
static struct {
    ClockTick5msCallback volatile onTick; // 引用唯一的中断回调，未绑定时为空。
    void *volatile context; // 引用调用方提供的常驻上下文，仅在中断回调期间借用。
} TickClient;

// ============================================================================
// 时基回调绑定，负责在关中断区间成对更新回调及其上下文。
// ============================================================================
void BSP_ClockTick5ms_Bind(ClockTick5msCallback onTick, void *context)
{
    uint32_t previous = __save_irq();
    TickClient.context = context;
    TickClient.onTick = onTick;
    __restore_irq(previous);
}

// ============================================================================
// 短时计数读取，负责在同一快照中合成整节拍和周期内计数。
// ============================================================================
// 关中断避免软件节拍变化；若硬件已重装但中断尚未处理，临时补一个节拍。
uint32_t BSP_ClockTick5ms_GetCycles(void)
{
    uint32_t previous = __save_irq();
    uint32_t ticks = ClockTick5ms;
    uint32_t pending = SysTick->SR & 1U;
    uint32_t count = SYSTICK_CNTLR;
    if (pending == 0U && (SysTick->SR & 1U) != 0U) {
        pending = 1U;
        count = SYSTICK_CNTLR;
    }
    if (pending != 0U) ++ticks;
    __restore_irq(previous);
    return ticks * CLOCK_TICK5MS_CYCLES + count;
}

/* HCLK=144 MHz，SysTick 选 HCLK/8=18 MHz；90000 个周期为 5 ms。
 * 向上计数并自动从 0 重装，比较值设为 90000-1。 */
void BSP_ClockTick5ms_Init(void)
{
    SysTick->CTLR = 0u;         /* 停止计数，关闭计数器中断。 */
    PFIC->IPRIOR[SysTick_IRQn] = 0xE0u; /* 低于全部设备 IRQ，超时接管不得打断设备 ISR。 */
    PFIC->IPRR[0] = 1u << SysTick_IRQn; /* 清 SysTick pending。 */
    SYSTICK_CMPLR = CLOCK_TICK5MS_CYCLES - 1U;
    SysTick->CTLR = 0x20u;      /* INIT：把向上计数器置 0。 */
    SysTick->SR = 0u;           /* CNTIF 写 0 清除。 */
    ClockTick5ms = 0u;
    PFIC->IENR[0] = 1u << SysTick_IRQn; /* 先放行 IRQ，再启动计数。 */
    SysTick->CTLR = 0x0Bu;      /* HCLK/8、向上计数、自动重装、中断和计数使能。 */
}

/* 向量表中的 SysTick IRQ：清比较标志并累计一个 5 ms 节拍。 */
void SysTick_Handler(void)
    __attribute__((interrupt("WCH-Interrupt-fast")));

void SysTick_Handler(void)
{
    if ((SysTick->SR & 0x01u) != 0u) {
        SysTick->SR = 0u;
        ++ClockTick5ms;
        ClockTick5msCallback onTick = TickClient.onTick;
        if (onTick != NULL) onTick(TickClient.context, ClockTick5ms);
    }
}

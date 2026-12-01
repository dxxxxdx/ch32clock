#include "IRQ.h"
#include "ch32v20x.h"
#include "clocktick.h"

/* 仅引用适配层绑定的边沿处理函数，BSP 不访问组件实例。 */
static void (*EncoderOnEdge)(uint8_t ab, uint8_t phaseChanged, uint8_t pressed, uint32_t now);

void BSP_EC11_Bind(void (*onEdge)(uint8_t ab, uint8_t phaseChanged, uint8_t pressed, uint32_t now))
{
    EncoderOnEdge = onEdge;
}

uint8_t BSP_EC11_ReadAB(void)
{
    return (uint8_t)((GPIOA->INDR >> 6U) & 3U);
}

uint8_t BSP_EC11_ReadButton(void)
{
    return (GPIOA->INDR & GPIO_Pin_5) == 0U;
}

uint32_t BSP_EC11_Lock(void)
{
    uint32_t previous = (PFIC->ISR[1] >> (EXTI9_5_IRQn - 32U)) & 1U;
    PFIC->IRER[1] = 1U << (EXTI9_5_IRQn - 32U);
    __asm__ volatile ("fence iorw, iorw" ::: "memory");
    return previous;
}

void BSP_EC11_Unlock(uint32_t previous)
{
    __asm__ volatile ("fence rw, rw" ::: "memory");
    if (previous != 0U) PFIC->IENR[1] = 1U << (EXTI9_5_IRQn - 32U);
}

/* 配置 DMA1_CH6、I2C1 事件/错误和旋钮 EXTI5~7 的中断优先级与使能。
 * 调用前先完成 GPIO 和 I2C/DMA 初始化，避免在硬件未就绪时放行中断。 */
void BSP_IRQ_Init(void)
{
    /* PA5=旋钮按键，PA6/PA7=两相；EXTI5~7 共用 EXTI9_5 IRQ。 */
    RCC->APB2PCENR |= RCC_APB2Periph_AFIO; /* AFIO 时钟。 */
    EXTI->INTENR &= ~0x000000E0u;
    AFIO->EXTICR[1] &= 0xFFFF000Fu;

    /* 按键只捕获按下沿；旋钮两相捕获上升沿和下降沿。 */
    EXTI->RTENR = (EXTI->RTENR & ~0x000000E0u) | 0x000000C0u;
    EXTI->FTENR |= 0x000000E0u;
    EXTI->INTFR = 0x000000E0u;

    PFIC->IPRIOR[32] = 0x40u; /* DMA1 Channel6。 */
    PFIC->IPRIOR[39] = 0x20u; /* EXTI9_5。 */
    PFIC->IPRIOR[47] = 0x40u; /* I2C1 事件：SB、ADDR、BTF。 */
    PFIC->IPRIOR[48] = 0x20u; /* I2C1 错误：含 NACK。 */
    PFIC->IPRR[1] = 0x00018081u; /* 清四路 pending。 */
    PFIC->IENR[1] = 0x00018081u; /* 使能四路 IRQ。 */

    EXTI->INTENR |= 0x000000E0u;
}

// ============================================================================
// 编码器共享中断，负责确认边沿、读取引脚并分发给已绑定的组件回调。
// ============================================================================
// 先清本次中断标志，再用同一次引脚快照构造两相电平和按下沿。
void EXTI9_5_IRQHandler(void)
    __attribute__((interrupt("WCH-Interrupt-fast")));

void EXTI9_5_IRQHandler(void)
{
    uint32_t pending = EXTI->INTFR & 0x000000E0U;
    EXTI->INTFR = pending;
    if (pending == 0U) return;
    uint32_t pins = GPIOA->INDR;
    uint8_t ab = (uint8_t)((pins >> 6U) & 3U);
    uint8_t pressed = (pending & GPIO_Pin_5) != 0U && (pins & GPIO_Pin_5) == 0U;
    EncoderOnEdge(ab, (pending & (GPIO_Pin_6 | GPIO_Pin_7)) != 0U, pressed, ClockTick5ms);
}

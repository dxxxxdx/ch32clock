#include "TIM.h"
#include "ch32v20x.h"

#define TIM3_COUNTER_HZ 1000000u
#define TIM3_INPUT_HZ 72000000u /* HCLK=144 MHz，APB1=/4，TIM3 时钟=2×PCLK1。 */

static uint16_t timHalfPeriod(void)
{
    return (uint16_t)(((uint32_t)TIM3->ATRLR + 1u) / 2u);
}

/* 配置 PB1 为 TIM3_CH4 PWM1；先保持低电平，避免上电时蜂鸣器长鸣。 */
void BSP_TIM_Init(void)
{
    RCC->APB1PCENR |= RCC_APB1Periph_TIM3; /* TIM3 时钟。 */
    RCC->APB2PCENR |= RCC_APB2Periph_GPIOB; /* GPIOB 时钟。 */
    GPIOB->BCR = 0x00000002u;      /* 预置 PB1 低电平。 */
    GPIOB->CFGLR = (GPIOB->CFGLR & ~0x000000F0u) | 0x00000020u;

    TIM3->CTLR1 = 0u;              /* 先停止计数。 */
    TIM3->CCER = 0u;
    TIM3->PSC = (uint16_t)(TIM3_INPUT_HZ / TIM3_COUNTER_HZ - 1u); /* 72 MHz → 1 MHz。 */
    TIM3->ATRLR = 999u;            /* 默认 1 kHz；启用前 CCR4=0，实际不发声。 */
    TIM3->CNT = 0u;
    TIM3->CHCTLR2 = TIM_OC4M_1 | TIM_OC4M_2;       /* CH4 PWM1，输出比较，关闭预装载。 */
    TIM3->CH4CVR = 0u;             /* PWM1 的 0% 占空比使 PB1 保持低电平。 */
    TIM3->CCER = TIM_CC4E;          /* CH4 输出使能，正极性。 */
    TIM3->SWEVGR = 0x0001u;        /* UG：装入 PSC，并从新周期开始。 */
    TIM3->INTFR = 0u;              /* 清 UG 产生的更新标志。 */
    TIM3->CTLR1 = TIM_CEN;         /* 开始计数；输出仍为低电平。 */
    GPIOB->CFGLR = (GPIOB->CFGLR & ~0x000000F0u) | 0x000000A0u;
    /* 最后才把 PB1 交给定时器，避免配置期间出现高电平。 */
}

// ============================================================================
// 蜂鸣器 PWM 输出设置，负责将频率换算为周期，并在同一次调用应用音量。
// ============================================================================
// 1. 零频率或零音量静音；2. 按最接近的整数计数换算周期，静音换频后再应用音量。
void BSP_TIM_SetOutput(uint16_t frequencyHz, uint8_t level)
{
    // 1. 先处理静音，频率为零时不得进入周期除法。
    if (frequencyHz == 0U || level == 0U) {
        BSP_TIM_DisableOutput();
        return;
    }

    // 2. 周期为计数频率除以目标频率，四舍五入；ARR 为周期减一，由底层接口限制范围。
    uint32_t period = (TIM3_COUNTER_HZ + frequencyHz / 2U) / frequencyHz;
    BSP_TIM_DisableOutput();
    BSP_TIM_SetAutoReload(period - 1U);
    BSP_TIM_SetVolume(level);
}

void BSP_TIM_SetAutoReload(uint32_t ar)
{
    if (ar < 1u) ar = 1u;
    if (ar > 0xFFFFu) ar = 0xFFFFu; /* TIM3 的 ARR 为 16 位。 */

    uint8_t wasEnabled = TIM3->CH4CVR != 0u;
    TIM3->CH4CVR = 0u;             /* 换频前先让输出变低。 */
    TIM3->CTLR1 &= (uint16_t)~TIM_CEN;
    TIM3->ATRLR = (uint16_t)ar;
    TIM3->CNT = 0u;
    TIM3->SWEVGR = 0x0001u;
    TIM3->INTFR = 0u;
    if (wasEnabled != 0u) TIM3->CH4CVR = timHalfPeriod();
    TIM3->CTLR1 |= TIM_CEN;
}

void BSP_TIM_EnableOutput(void)
{
    TIM3->CNT = 0u;
    TIM3->CH4CVR = timHalfPeriod();
}

void BSP_TIM_SetVolume(uint8_t level)
{
    if (level > 5) level = 5;
    TIM3->CH4CVR = ((uint32_t)TIM3->ATRLR + 1u) * level / 10u;
}

void BSP_TIM_DisableOutput(void)
{
    /* 保持 CH4 和计数器运行，CCR4=0 才能保证 PB1 被持续驱动为低。 */
    TIM3->CH4CVR = 0u;
}

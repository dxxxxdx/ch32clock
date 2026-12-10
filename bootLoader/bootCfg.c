#include "bootCfg.h"
#include "BSP/systemInit.h"
#include "BSP/clocktick.h"
#include "Component/EC11/EC11.h"
#include "Component/oled/oled.h"
#include "ch32v20x.h"

uint8_t Boot_Check(void)
{
    if (g_EC11.readButton() == 0U) return 0U;
    return BSP_USBHostStarted_Block();
}

/* 原项目尚未实现系统 BootLoader 跳转，保持原有停留行为。 */

static
void jumpToWchBootloader(void)
{
    __disable_irq();

    SysTick->CTLR = 0U;
    SysTick->SR = 0U;

    // 当前 SYSCLK 为 144MHz，HCLK 四分频后为 36MHz。
    RCC->CFGR0 = (RCC->CFGR0 & ~RCC_HPRE) | RCC_HPRE_DIV4;

    __asm__ volatile (
        "fence iorw, iorw\n\t"
        "li t0, 0x1FFF8000\n\t"
        "jr t0\n\t"
        :
        :
        : "t0", "memory"
    );
    
}

// ============================================================================
// 启动模式入口，负责显示提示并在一秒观察期内接纳编码器取消操作。
// ============================================================================
// 1. 提交启动画面；2. 持续推进显示并观察事件计数；3. 未取消则进入原有占位入口。
void Boot_Enter(void)
{
    // 1. 启动模块仅运行一次，直接引用板载组件，不额外构造业务对象。
    oled_clearBuffer(&g_OLED);
    oled_setString(&g_OLED, 0U, "bootloader mode", 15U);
    oled_Flush(&g_OLED);

    // 2. 保留进入时的计数作为取消判断基线，不取走中断写入的事件。
    const uint8_t forwardAtStart = g_EC11.forwardCount;
    const uint8_t reverseAtStart = g_EC11.reverseCount;
    const uint8_t pressAtStart = g_EC11.pressCount;
    uint32_t startTick = ClockTick5ms;
    while ((uint32_t)(ClockTick5ms - startTick) < 200U) {
        OLED_Service(&g_OLED);
        if (g_EC11.forwardCount != forwardAtStart ||
            g_EC11.reverseCount != reverseAtStart ||
            g_EC11.pressCount != pressAtStart) return;
    }
    // 3. 保留原项目的待实现入口，不补充跳转或分区功能。
    jumpToWchBootloader();
    for (;;);
}

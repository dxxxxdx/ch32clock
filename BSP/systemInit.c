#include "systemInit.h"
#include "ch32v20x.h"
#include "system_ch32v20x.h"
#include "GPIO.h"
#include "I2C.h"
#include "clocktick.h"
#include "TIM.h"
/* 启动擦写测试与配置区共用第一页，正常使用配置存储时必须关闭。 */
#define DEBUG_PERIPHERALTEST_ENABLE 0
#include "DEBUG/PeripheralTest.h"


// ============================================================================
// 板级初始化，负责依次准备系统时钟、GPIO、PWM、时基和 I2C DMA。
// ============================================================================
// 启动汇编直接进入 main，SystemInit 仅在此调用；外设中断须待组件绑定后再使能。
void BSP_SystemInit(void)
{
    SystemInit();          /* HSE 8 MHz → 系统时钟 144 MHz */

    DEBUG_PERIPHERALTEST();
    BSP_GPIO_Init();       /* PA5~7 旋钮输入，APB1 分频到 36 MHz */
    BSP_TIM_Init();        /* TIM3_CH4 就绪，PB1 默认低电平。 */
    BSP_ClockTick5ms_Init(); /* SysTick 每 5 ms 中断一次 */

    BSP_DMA_I2C_Init();    /* I2C1 400 kHz、DMA1 Channel6 */
    /* 上电先探测 OLED：7 位地址 0x3C，线上写地址 0x78；结果不阻断启动。 */
    (void)BSP_I2C_IsReady(0x78U);
}

/* G6U6 使用 USBD（0x40005C00），不是 USBFS（0x50000000）。 */
#define BOOT_USB_CNTR  (*(volatile uint32_t *)(uintptr_t)0x40005C40u)
#define BOOT_USB_ISTR  (*(volatile uint32_t *)(uintptr_t)0x40005C44u)
#define BOOT_USB_DADDR (*(volatile uint32_t *)(uintptr_t)0x40005C4Cu)
#define BOOT_USB_RESET_EVENT 0x0400u
#define BOOT_USB_DETACH_TICKS 4u /* 20 ms，保证主机看见断开。 */
#define BOOT_USB_PROBE_TICKS 200u /* 5 ms × 200 = 1 s。 */

// ============================================================================
// USB 启动探测，负责临时接入设备并观察主机总线复位。
// ============================================================================
// 先断开 20 ms，再接入并观察最多 1 秒；返回前必须断开上拉并关闭 USBD。
uint8_t BSP_USBHostStarted_Block(void)
{
    uint8_t hostStarted = 0u;
    uint32_t startTick;

    EXTEN->EXTEN_CTR &= ~EXTEN_USBD_PU_EN;
    RCC->CFGR0 = (RCC->CFGR0 & ~0x00C00000u) | 0x00800000u; /* 144 MHz / 3 = 48 MHz。 */
    RCC->APB1PCENR |= RCC_USBEN;

    BOOT_USB_CNTR = 0x0001u; /* FRES：复位 USBD 控制器。 */
    BOOT_USB_CNTR = 0u;      /* 退出复位并使能 USB 模拟部分，不开 USB 中断。 */
    BOOT_USB_ISTR = 0u;      /* 清掉本地复位期间留下的状态。 */
    BOOT_USB_DADDR = 0x0080u; /* EF：启用地址 0 的设备功能。 */
    GPIOA->CFGHR = (GPIOA->CFGHR & ~0x000FF000u) | 0x00044000u; /* PA11/12 浮空输入。 */
    startTick = ClockTick5ms;
    while ((uint32_t)(ClockTick5ms - startTick) < BOOT_USB_DETACH_TICKS) { }
    EXTEN->EXTEN_CTR |= EXTEN_USBD_PU_EN; /* D+ 内部上拉，通知主机设备接入。 */

    startTick = ClockTick5ms;
    do {
        if ((BOOT_USB_ISTR & BOOT_USB_RESET_EVENT) != 0u) {
            hostStarted = 1u;
            break;
        }
    } while ((uint32_t)(ClockTick5ms - startTick) < BOOT_USB_PROBE_TICKS);

    EXTEN->EXTEN_CTR &= ~EXTEN_USBD_PU_EN; /* 先让主机看到设备断开。 */
    BOOT_USB_DADDR = 0u;
    BOOT_USB_CNTR = 0x0002u; /* PDWN：关闭 USBD 模拟部分。 */
    RCC->APB1PCENR &= ~RCC_USBEN;
    return hostStarted;
}


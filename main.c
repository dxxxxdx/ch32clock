#include "App/pomodoro.h"
#include "BSP/systemInit.h"
#include "BSP/IRQ.h"
#include "bootLoader/bootCfg.h"

// ============================================================================
// 程序入口，负责按依赖顺序初始化硬件、绑定组件并进入应用周期服务。
// ============================================================================
int main(void)
{
    BSP_SystemInit();
    EC11_CH32_Init();
    BSP_IRQ_Init();
    if (oled_Init(g_Pomodoro.devices.display) != OLED_OK) for (;;) { }
    if (Boot_Check() != 0U) Boot_Enter();
    Pomodoro_Init(&g_Pomodoro);
    for (;;) Pomodoro_Service(&g_Pomodoro);
}


#include "BSP/systemInit.h"
#include "BSP/IRQ.h"
#include "bootLoader/bootCfg.h"
#include "Component/EC11/EC11.h"
#include "Component/oled/oled.h"
#include "App/APPManager.h"

// ============================================================================
// 程序入口，负责按依赖顺序初始化硬件、绑定组件并进入应用周期服务。
// ============================================================================
int main(void)
{
    BSP_SystemInit();
    EC11_CH32_Init();
    BSP_IRQ_Init();
    if (oled_Init(&g_OLED) != OLED_OK) for (;;) { }
    if (Boot_Check() != 0U) Boot_Enter();
    // 初始化结果保留在管理器状态中，主循环持续维护设备并调度已注册应用。
    (void)APPManager_Init(&g_APPManager);
    for (;;) APPManager_Service(&g_APPManager);
}

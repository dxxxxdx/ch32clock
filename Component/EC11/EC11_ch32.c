#include "EC11.h"
#include "BSP/IRQ.h"

/* 板级回调仅绑定唯一实例，解码和事件状态仍由组件持有。 */
static void recordEdge(uint8_t ab, uint8_t phaseChanged, uint8_t pressed, uint32_t now)
{
    EC11_RecordEdge(&g_EC11, ab, phaseChanged, pressed, now);
}

void EC11_CH32_Init(void)
{
    g_EC11.previousAB = BSP_EC11_ReadAB();
    BSP_EC11_Bind(recordEdge);
}

EC11 g_EC11 = {
    .readButton = BSP_EC11_ReadButton,
    .lock = BSP_EC11_Lock,
    .unlock = BSP_EC11_Unlock,
};

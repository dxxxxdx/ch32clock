#ifndef CH32CLOCK_IRQ_H
#define CH32CLOCK_IRQ_H

#include <stdint.h>

/* 完成 GPIO、I2C/DMA 初始化和编码器回调绑定后调用，最后放行外设中断。 */
void BSP_IRQ_Init(void);
/* 编码器适配层在中断使能前绑定唯一边沿处理函数；回调必须有效。 */
void BSP_EC11_Bind(void (*onEdge)(uint8_t ab, uint8_t phaseChanged, uint8_t pressed, uint32_t now));
/* PA7 为 A 相、PA6 为 B 相，返回值 bit1=A、bit0=B。 */
uint8_t BSP_EC11_ReadAB(void);
uint8_t BSP_EC11_ReadButton(void);
/* 仅屏蔽 EXTI9_5；成对调用，恢复进入前的使能状态。 */
uint32_t BSP_EC11_Lock(void);
void BSP_EC11_Unlock(uint32_t previous);

#endif

#ifndef CH32CLOCK_SYSTEMINIT_H
#define CH32CLOCK_SYSTEMINIT_H

#include <stdint.h>

/* 初始化系统时钟、GPIO、PWM、时基和 I2C/DMA；外设中断由入口最后放行。 */
void BSP_SystemInit(void);
/* 启动阶段同步探测 USB 主机复位，返回前断开上拉并关闭 USBD。 */
uint8_t BSP_USBHostStarted_Block(void);

#endif

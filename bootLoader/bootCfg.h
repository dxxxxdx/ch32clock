#ifndef CH32CLOCK_BOOTCFG_H
#define CH32CLOCK_BOOTCFG_H

#include <stdint.h>

/* 上电按住 EC11 且 USB 主机发来总线复位时返回 1，仅在初始化阶段调用。 */
uint8_t Boot_Check(void);
/* 显示启动模式并观察 1 秒；编码器事件可取消，真正的 ROM 跳转仍为原有占位。 */
void Boot_Enter(void);

#endif

#ifndef CH32CLOCK_CLOCKTICK_H
#define CH32CLOCK_CLOCKTICK_H
#include <stdint.h>

/* SysTick 每 5 ms 加 1；在中断中写、在主循环中读。 */
extern volatile uint32_t ClockTick5ms;

enum { CLOCK_TICK5MS_CYCLES = 90000U }; // 正常 HCLK/8 下一个 5ms 周期的计数值。

typedef void (*ClockTick5msCallback)(void *context, uint32_t now);

/* 绑定唯一的 5ms 中断回调和常驻上下文，传入空回调可解除绑定。
 * 在 ClockTick5ms 累加后调用；回调必须及时返回，不得执行 App 业务或阻塞操作。 */
void BSP_ClockTick5ms_Bind(ClockTick5msCallback onTick, void *context);

/* 读取节拍和周期内计数合成的 18MHz 时间戳，仅用于短时间无符号差值。
 * 关中断期间可能丢失整周期，且 Flash 降频时计数速率改变，不能用于长期墙钟计时。 */
uint32_t BSP_ClockTick5ms_GetCycles(void);

/* 配置 SysTick 为 5 ms 周期，放行其 PFIC 中断并启动计数；先配置系统时钟。 */
void BSP_ClockTick5ms_Init(void);

#endif //CH32CLOCK_CLOCKTICK_H

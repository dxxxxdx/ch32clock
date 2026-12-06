#ifndef CH32CLOCK_TIM_H
#define CH32CLOCK_TIM_H
#include <stdint.h>

/* TIM3_CH4 → PB1，供蜂鸣器使用。调用前先完成 BSP_GPIO_Init()。
 * TIM3 计数频率为 1 MHz，输出默认关闭（PB1 保持低电平）。 */
void BSP_TIM_Init(void);
/* 一次设置 PWM 频率及音量；frequencyHz 为零或 level 为零时静音。
 * 先静音再更新周期，最后设置 0～5 音量；周期按 1MHz 计数换算并限制到硬件范围。 */
void BSP_TIM_SetOutput(uint16_t frequencyHz, uint8_t level);
/* ar 是 16 位 ARR 寄存器值，方波频率约为 1000000/(ar+1) Hz。
 * 传入值限制到 1..65535；修改时保持当前的输出开/关状态。 */
void BSP_TIM_SetAutoReload(uint32_t ar);
/* 输出约 50% 占空比的方波。 */
void BSP_TIM_EnableOutput(void);
/* 音量 1～5 对应 10%～50% PWM 占空比，0 表示静音。 */
void BSP_TIM_SetVolume(uint8_t level);
/* 将 PWM 比较值清零，让 PB1 持续输出低电平。 */
void BSP_TIM_DisableOutput(void);

#endif //CH32CLOCK_TIM_H

#ifndef CH32CLOCK_BUZZER_H
#define CH32CLOCK_BUZZER_H

#include <stdint.h>
#include "BuzzerTone.h"

/* 蜂鸣器持有限时播放状态，引用平台的两个输出操作，无需额外操作表。 */
typedef struct Buzzer {
    void (*const setOutput)(BuzzerTone tone, uint8_t volume); // 引用平台 PWM 接口，一次设置音调和音量。
    void (*const stop)(void); // 引用平台静音接口，负责让引脚持续输出低电平。
    uint32_t startedAt; // 最近一次播放开始时的 5 ms 节拍。
    uint32_t durationTicks; // 本次播放持续的 5 ms 节拍数。
    uint8_t ringing; // 发声标志位，仅由播放、停止和周期服务维护。
} Buzzer;

extern Buzzer g_Buzzer;

/* self 及平台接口必须有效；以下接口仅在主循环调用，now 使用同一 5 ms 时基。
 * tone 为 Hz；OFF、零音量或零时长立即停止，音量大于 5 时限制为 5。 */
void Buzzer_Play(Buzzer *self, BuzzerTone tone, uint8_t volume, uint32_t now, uint32_t durationTicks);
void Buzzer_Stop(Buzzer *self);
void Buzzer_Service(Buzzer *self, uint32_t now);

#endif

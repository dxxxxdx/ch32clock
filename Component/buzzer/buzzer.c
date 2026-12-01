#include "buzzer.h"

// ============================================================================
// 蜂鸣器停止，负责关闭平台输出并清除发声标志位。
// ============================================================================
void Buzzer_Stop(Buzzer *const self)
{
    self->stop();
    self->ringing = 0U;
}

// ============================================================================
// 蜂鸣器限时播放，负责记录起始节拍、持续时长并设置输出音量。
// ============================================================================
// 零音量或零时长直接停止；非零音量限制到 1～5，周期服务负责到时关闭。
void Buzzer_Play(Buzzer *const self, uint8_t volume, uint32_t now, uint32_t durationTicks)
{
    if (volume == 0U || durationTicks == 0U) {
        Buzzer_Stop(self);
        return;
    }
    if (volume > 5U) volume = 5U;
    self->startedAt = now;
    self->durationTicks = durationTicks;
    self->ringing = 1U;
    self->setVolume(volume);
}

// ============================================================================
// 蜂鸣器周期服务，负责在播放时长结束后停止输出。
// ============================================================================
void Buzzer_Service(Buzzer *const self, uint32_t now)
{
    if (self->ringing && now - self->startedAt >= self->durationTicks)
        Buzzer_Stop(self);
}

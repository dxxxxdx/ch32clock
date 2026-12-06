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
// 蜂鸣器限时播放，负责记录起始节拍、持续时长，并统一设置音调和音量。
// ============================================================================
// 1. 静音音调、零音量或零时长直接停止；2. 记录播放状态并分发音调和音量，到时由 Service 关闭。
void Buzzer_Play(Buzzer *const self, BuzzerTone tone, uint8_t volume, uint32_t now, uint32_t durationTicks)
{
    // 1. OFF 不进入平台的频率换算，静音请求统一归还给停止接口。
    if (tone == BUZZER_TONE_OFF || volume == 0U || durationTicks == 0U) {
        Buzzer_Stop(self);
        return;
    }
    if (volume > 5U) volume = 5U;
    // 2. 更新本次限时播放数据，由同一个平台调用应用音调和音量。
    self->startedAt = now;
    self->durationTicks = durationTicks;
    self->ringing = 1U;
    self->setOutput(tone, volume);
}

// ============================================================================
// 蜂鸣器周期服务，负责在播放时长结束后停止输出。
// ============================================================================
void Buzzer_Service(Buzzer *const self, uint32_t now)
{
    if (self->ringing && now - self->startedAt >= self->durationTicks)
        Buzzer_Stop(self);
}

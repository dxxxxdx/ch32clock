#include "EC11.h"

/* A 相先闭合为正向：11→01→00→10→11；往返抖动的增量互相抵消。 */
static const int8_t QuadratureDelta[16] = {
     0, -1,  1,  0,
     1,  0,  0, -1,
    -1,  0,  0,  1,
     0,  1, -1,  0,
};

// ============================================================================
// 编码器边沿处理，负责解码旋转并记录本节拍内的一个有效事件。
// ============================================================================
// 1. 解码两相变化；2. 按下沿优先于旋转；3. 按节拍限流并饱和累加计数。
void EC11_RecordEdge(EC11 *const self, uint8_t ab, uint8_t phaseChanged, uint8_t pressed, uint32_t now)
{
    // 1. 根据前后两相电平计算相位增量，同时跳变表示漏采，丢弃残留增量。
    int8_t rotation = 0;
    if (phaseChanged != 0U) {
        if ((self->previousAB ^ ab) == 3U) self->quarterSteps = 0;
        else self->quarterSteps += QuadratureDelta[(self->previousAB << 2U) | ab];
        self->previousAB = ab;
        // 00/11 为定位点，两次有效相位变化记一格，保持原来的半周期解码规则。
        if (ab == 0U || ab == 3U) {
            if (self->quarterSteps >= 2) rotation = 1;
            else if (self->quarterSteps <= -2) rotation = -1;
            self->quarterSteps = 0;
        }
    }

    // 2. 没有完整转动或按下沿时结束；同一次边沿中按下优先。
    if (rotation == 0 && pressed == 0U) return;
    // 3. 同一节拍最多接纳一个事件，计数满时保持饱和，避免回绕丢失事件。
    if (self->hasLastEventTick != 0U && self->lastEventTick5ms == now) return;
    self->lastEventTick5ms = now;
    self->hasLastEventTick = 1U;
    if (pressed != 0U) {
        if (self->pressCount != UINT8_MAX) ++self->pressCount;
    } else if (rotation > 0) {
        if (self->forwardCount != UINT8_MAX) ++self->forwardCount;
    } else if (self->reverseCount != UINT8_MAX) ++self->reverseCount;
}

// ============================================================================
// 编码器主循环采样，负责原子取走事件并读取当前按键电平。
// ============================================================================
// 屏蔽编码器中断后读取、清零计数，最后恢复进入前的中断状态。
void EC11_Read(EC11 *const self, EC11Input *const input)
{
    uint32_t previous = self->lock();
    input->forwardSteps = self->forwardCount;
    input->reverseSteps = self->reverseCount;
    input->rotation = (int16_t)input->forwardSteps - input->reverseSteps;
    input->buttonDown = self->readButton() != 0U;
    self->forwardCount = self->reverseCount = self->pressCount = 0U;
    self->unlock(previous);
}

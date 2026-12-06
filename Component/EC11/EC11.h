#ifndef CH32CLOCK_EC11_H
#define CH32CLOCK_EC11_H

#include <stdint.h>

/* 组件持有解码状态和事件计数；中断记录，主循环在临界区取走计数。 */
typedef struct EC11 {
    uint8_t (*const readButton)(void); // 引用平台按键采样接口，返回非零表示按下。
    uint32_t (*const lock)(void); // 引用平台临界区入口，仅屏蔽编码器中断并返回原状态。
    void (*const unlock)(uint32_t previous); // 引用平台临界区出口，必须恢复原中断状态。
    volatile uint8_t forwardCount; // 中断维护的正转事件数，主循环取走后清零。
    volatile uint8_t reverseCount; // 中断维护的反转事件数，主循环取走后清零。
    volatile uint8_t pressCount; // 中断维护的按下事件数，供启动检查观察。
    uint8_t previousAB; // 上一次两相电平，仅由初始化和中断解码更新。
    int8_t quarterSteps; // 当前定位点之间的相位增量，仅由中断解码更新。
    uint8_t hasLastEventTick; // 已记录过事件的标志位，避免漏掉第 0 个节拍。
    uint32_t lastEventTick5ms; // 上一次接纳事件的节拍，仅由中断更新。
} EC11;

typedef struct {
    int16_t rotation; // 本次取走的正转数减反转数，范围为 -255～255。
    uint8_t buttonDown; // 本次采样的按下状态，归一化为 0 或 1。
    uint8_t forwardSteps; // 本次取走的正转步数，供管理器独立分发正转回调。
    uint8_t reverseSteps; // 本次取走的反转步数，供管理器独立分发反转回调。
} EC11Input;

extern EC11 g_EC11;

/* GPIO 初始化后、外设中断使能前调用一次，绑定板级边沿回调和两相初态。 */
void EC11_CH32_Init(void);
/* 仅由平台边沿回调调用；ab 为两位原始电平，phaseChanged/pressed 分别表示两相边沿/按下沿。 */
void EC11_RecordEdge(EC11 *self, uint8_t ab, uint8_t phaseChanged, uint8_t pressed, uint32_t now);
/* self、input 及平台接口必须有效；主循环在同一临界区取走计数并采样按键。 */
void EC11_Read(EC11 *self, EC11Input *input);

#endif

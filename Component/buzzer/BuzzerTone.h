#ifndef CH32CLOCK_BUZZER_TONE_H
#define CH32CLOCK_BUZZER_TONE_H

#include <stdint.h>

/* 公共音调类型，数值为频率 Hz；预定义音符按十二平均律取近似整数频率。
 * OFF 表示静音，必须在频率除法前单独处理；本头文件不依赖硬件接口。 */
typedef uint16_t BuzzerTone;
enum {
    BUZZER_TONE_OFF = 0,
    BUZZER_TONE_C4  = 262,
    BUZZER_TONE_CS4 = 277,
    BUZZER_TONE_D4  = 294,
    BUZZER_TONE_DS4 = 311,
    BUZZER_TONE_E4  = 330,
    BUZZER_TONE_F4  = 349,
    BUZZER_TONE_FS4 = 370,
    BUZZER_TONE_G4  = 392,
    BUZZER_TONE_GS4 = 415,
    BUZZER_TONE_A4  = 440,
    BUZZER_TONE_AS4 = 466,
    BUZZER_TONE_B4  = 494,
    BUZZER_TONE_C5  = 523,
    BUZZER_TONE_CS5 = 554,
    BUZZER_TONE_D5  = 587,
    BUZZER_TONE_DS5 = 622,
    BUZZER_TONE_E5  = 659,
    BUZZER_TONE_F5  = 698,
    BUZZER_TONE_FS5 = 740,
    BUZZER_TONE_G5  = 784,
    BUZZER_TONE_GS5 = 831,
    BUZZER_TONE_A5  = 880,
    BUZZER_TONE_AS5 = 932,
    BUZZER_TONE_B5  = 988,
    BUZZER_TONE_C6  = 1047,
};

#endif //CH32CLOCK_BUZZER_TONE_H

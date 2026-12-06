#ifndef POMODORO_DIGIT_FONT_H
#define POMODORO_DIGIT_FONT_H

#include <stdint.h>

/* 字模按 SSD1306 页格式存储；每页宽度为完整的 32 位字。 */
typedef struct {
    uint8_t widthWords; // 每页字模宽度，单位为 32 位字。
    uint8_t pageCount; // 单个数字占用的 OLED 页数。
    const uint32_t *const glyphs; // 引用 Flash 中按数字、页顺序紧密排列的字模。
} DigitFont;

extern const DigitFont CountdownDigits;
extern const DigitFont SettingDigits;
extern const uint32_t CountdownColon[];

#endif

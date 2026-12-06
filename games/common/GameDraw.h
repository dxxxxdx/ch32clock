#ifndef CH32CLOCK_GAME_DRAW_H
#define CH32CLOCK_GAME_DRAW_H

#include "App/app.h"

/* 应用共用的绘图辅助，仅在本次 App 回调中借用后台显存，不持有像素缓冲。 */
enum { GAME_SCREEN_HEIGHT = OS_DISPLAY_PAGES * 8U, GAME_TEXT_COLUMNS = 21U };

// ============================================================================
// 单像素绘制，负责裁剪屏幕外坐标并置亮目标位。
// ============================================================================
static inline void GameDraw_Pixel(uint8_t *pixels, int16_t x, int16_t y)
{
    if ((uint16_t)x >= OS_DISPLAY_WIDTH || (uint16_t)y >= GAME_SCREEN_HEIGHT) return;
    pixels[((uint16_t)y / 8U) * OS_DISPLAY_WIDTH + (uint16_t)x] |= (uint8_t)(1U << (y & 7));
}

// ============================================================================
// 矩形填充，负责先裁剪坐标，再按行置亮或清除目标区域。
// ============================================================================
static inline void GameDraw_Fill(uint8_t *pixels, int16_t x, int16_t y,
                                 int16_t width, int16_t height, uint8_t value)
{
    int16_t left = x < 0 ? 0 : x;
    int16_t top = y < 0 ? 0 : y;
    int16_t right = (int16_t)(x + width);
    int16_t bottom = (int16_t)(y + height);
    if (right > OS_DISPLAY_WIDTH) right = OS_DISPLAY_WIDTH;
    if (bottom > GAME_SCREEN_HEIGHT) bottom = GAME_SCREEN_HEIGHT;
    for (int16_t row = top; row < bottom; ++row) {
        uint8_t mask = (uint8_t)(1U << (row & 7));
        for (int16_t column = left; column < right; ++column) {
            uint16_t offset = (uint16_t)((row / 8) * OS_DISPLAY_WIDTH + column);
            if (value != 0U) pixels[offset] |= mask;
            else pixels[offset] &= (uint8_t)~mask;
        }
    }
}

// ============================================================================
// 矩形边框绘制，负责复用四条单像素宽的填充区域。
// ============================================================================
static inline void GameDraw_Rect(uint8_t *pixels, int16_t x, int16_t y,
                                 int16_t width, int16_t height)
{
    GameDraw_Fill(pixels, x, y, width, 1, 1U);
    GameDraw_Fill(pixels, x, (int16_t)(y + height - 1), width, 1, 1U);
    GameDraw_Fill(pixels, x, y, 1, height, 1U);
    GameDraw_Fill(pixels, (int16_t)(x + width - 1), y, 1, height, 1U);
}

// ============================================================================
// 精灵绘制，负责从 Flash 行位图读取亮点，宽度内的最高有效位表示最左侧像素。
// ============================================================================
// width 为 1～16，rows 至少包含 height 行，屏幕外亮点由 Pixel 裁剪。
static inline void GameDraw_Sprite(uint8_t *pixels, int16_t x, int16_t y,
                                   const uint16_t *rows, uint8_t width, uint8_t height)
{
    for (uint8_t row = 0U; row < height; ++row) {
        for (uint8_t column = 0U; column < width; ++column) {
            if ((rows[row] & (1U << (width - column - 1U))) != 0U)
                GameDraw_Pixel(pixels, (int16_t)(x + column), (int16_t)(y + row));
        }
    }
}

// ============================================================================
// 碰撞范围判断，负责判断两个不含右侧及下侧边界的矩形是否重叠。
// ============================================================================
static inline uint8_t GameDraw_Overlap(int16_t ax, int16_t ay, uint8_t aw, uint8_t ah,
                                      int16_t bx, int16_t by, uint8_t bw, uint8_t bh)
{
    return ax < bx + bw && ax + aw > bx && ay < by + bh && ay + ah > by;
}

// ============================================================================
// 固定宽度数字写入，负责写入指定数量的十进制位，字符串终止符由调用方持有。
// ============================================================================
static inline void GameDraw_Digits(char *text, uint32_t value, uint8_t digits)
{
    while (digits != 0U) {
        text[--digits] = (char)('0' + value % 10U);
        value /= 10U;
    }
}

// ============================================================================
// 居中文本绘制，负责将短提示限定在屏幕一行内，文本仅在当前调用期间借用。
// ============================================================================
static inline OS_RESULT GameDraw_Centered(uint8_t page, const char *text)
{
    char line[GAME_TEXT_COLUMNS + 1U];
    uint8_t length = 0U;
    while (length < GAME_TEXT_COLUMNS && text[length] != '\0') ++length;
    uint8_t padding = (uint8_t)((GAME_TEXT_COLUMNS - length + 1U) / 2U);
    for (uint8_t index = 0U; index < padding; ++index) line[index] = ' ';
    for (uint8_t index = 0U; index < length; ++index) line[padding + index] = text[index];
    line[padding + length] = '\0';
    return OSI.setString(page, line, (uint8_t)(padding + length));
}

// ============================================================================
// 暂停或结束面板绘制，负责清出背景、绘制边框，并给出恢复及返回桌面的提示。
// ============================================================================
static inline OS_RESULT GameDraw_Panel(uint8_t *pixels, const char *title, const char *action)
{
    GameDraw_Fill(pixels, 8, 19, 112, 36, 0U);
    OS_RESULT result = GameDraw_Centered(3U, title);
    if (result != OS_ACCEPT) return result;
    result = GameDraw_Centered(4U, action);
    if (result != OS_ACCEPT) return result;
    result = GameDraw_Centered(5U, "Hold: Root");
    if (result != OS_ACCEPT) return result;
    // setString 从页首复制文字，最后补边框，避免前导空格覆盖左边框。
    GameDraw_Rect(pixels, 8, 19, 112, 36);
    return OS_ACCEPT;
}

#endif //CH32CLOCK_GAME_DRAW_H

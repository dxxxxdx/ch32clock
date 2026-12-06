#ifndef CH32CLOCK_LOGO_H
#define CH32CLOCK_LOGO_H

#include <stdint.h>

enum {
    APP_LOGO_WIDTH = 32U,
    APP_LOGO_HEIGHT = 32U,
    APP_LOGO_PAGES = APP_LOGO_HEIGHT / 8U,
    APP_LOGO_BYTES = APP_LOGO_WIDTH * APP_LOGO_PAGES,
};

/* 32×32 单色图标，按 OLED 页排列；每字节从低位到高位表示同列自上而下的 8 个像素。
 * 每个 App 的图标对象必须为 const 并常驻 Flash，不放入共享 App 运行区。 */
typedef struct {
    const uint8_t logo[APP_LOGO_BYTES]; // 本图标持有的 128B 位图，零为黑、一为亮。
} Logo;

_Static_assert(sizeof(Logo) == 128U, "App logo must occupy 128 bytes");

#endif //CH32CLOCK_LOGO_H

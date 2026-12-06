#ifndef CH32CLOCK_DINO_APP_H
#define CH32CLOCK_DINO_APP_H

#include "App/app.h"

/* 自动向前跑，EC11 消抖确认按下后立即起跳，长按返回 Root。 */
/* 本局结束或正常返回桌面时，只有最高分提升才提交自己的 16B AppData。 */
extern const AppDescriptor g_DinoApp;

#endif //CH32CLOCK_DINO_APP_H

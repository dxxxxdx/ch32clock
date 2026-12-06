#ifndef CH32CLOCK_FLIGHT_APP_H
#define CH32CLOCK_FLIGHT_APP_H

#include "App/app.h"

/* EC11 每格直接移动 2px，不设置玩家移动速度上限；自动开火，单击暂停或重开，长按返回 Root。 */
/* 本局结束或正常返回桌面时，只有最高分提升才提交自己的 16B AppData。 */
extern const AppDescriptor g_FlightApp;

#endif //CH32CLOCK_FLIGHT_APP_H

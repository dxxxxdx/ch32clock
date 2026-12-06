#ifndef CH32CLOCK_POMODORO_APP_H
#define CH32CLOCK_POMODORO_APP_H

#include "App/app.h"

/* 旋转选择或编辑预设，单击确认/暂停，双击返回/完成编辑，长按保存并返回 Root。
 * 切出后丢弃本次倒计时，专注/休息预设仅通过本应用的 16B AppData 持久化。 */
extern const AppDescriptor g_PomodoroApp;

#endif //CH32CLOCK_POMODORO_APP_H

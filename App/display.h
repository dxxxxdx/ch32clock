#ifndef POMODORO_DISPLAY_H
#define POMODORO_DISPLAY_H
#include "pomodoro.h"
/* 仅在主循环调用，页面、预设和设置索引必须已经由业务层约束。 */
void Pomodoro_Draw(Pomodoro *app);
#endif

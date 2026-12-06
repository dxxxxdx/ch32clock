#ifndef CH32CLOCK_ROOT_APP_H
#define CH32CLOCK_ROOT_APP_H

#include "App/app.h"

/* Root 固定注册为 0 号应用，仅导出描述符，菜单与编辑状态由共享 App RAM 持有。 */
extern const AppDescriptor g_RootApp;

#endif //CH32CLOCK_ROOT_APP_H

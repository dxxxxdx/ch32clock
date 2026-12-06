#ifndef CH32CLOCK_INTERNALFLASH_CH32_H
#define CH32CLOCK_INTERNALFLASH_CH32_H

#include "InternalFlash.h"

/* CH32V203G6U6 平台实例，独占 0x08008000～0x08009FFF 的 32 个 256B 页。
 * 系统时钟初始化后，仅由主循环调用 Check、getUserData 和 Save_Block。 */
extern ConfigManager g_ConfigManager;

#endif

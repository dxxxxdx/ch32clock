#ifndef CH32CLOCK_INTERNALFLASH_CH32_H
#define CH32CLOCK_INTERNALFLASH_CH32_H

#include "InternalFlash.h"

/* CH32V203G6U6 平台实例，独占 0x08008000～0x080087FF 的 8 个 256B 页。
 * 系统时钟初始化后，仅由主循环调用 Check、getUserConfig 和 Save_Block。 */
extern ConfigManager g_ConfigManager;

#endif

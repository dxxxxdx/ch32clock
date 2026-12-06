#include "InternalFlash_ch32.h"
#include "App/Config/UserData.h"
#include "BSP/Flash.h"

/* 硬件边界由 CH32V203G6U6 的物理 Flash 布局决定；程序仍链接在前 32KB 零等待区。
 * 存档从原起点向后扩为 32 页、8KiB，旧 8 页记录仍在扫描范围内，无需搬迁或主动清空。
 * 本文件仅负责平台实例和 BSP 函数绑定。 */
enum {
    CONFIG_CH32_START_ADDRESS = 0x08008000U,
    CH32_NONZERO_FLASH_BEGIN = 0x08008000U,
    CH32_NONZERO_FLASH_END = 0x08038000U,
};

_Static_assert(CONFIG_CH32_START_ADDRESS % CONFIG_PAGE_BYTES == 0U,
               "Config start must be page aligned");
_Static_assert(CONFIG_CH32_START_ADDRESS >= CH32_NONZERO_FLASH_BEGIN &&
               CONFIG_CH32_START_ADDRESS <= CH32_NONZERO_FLASH_END - CONFIG_REGION_BYTES,
               "Config region must fit in CH32V203G6U6 nonzero-wait Flash");

/* 本平台持有唯一管理器及其 RAM 缓冲；仅绑定固件版本和BSP 的平台接口。
 * Check、读取和保存均由上层主动调用，不反向引用或更新番茄钟实例。 */
ConfigManager g_ConfigManager = {
    .startAddress = CONFIG_CH32_START_ADDRESS,
    .version = UserDataVersion,
    .status = CONFIG_NOT_FOUND,
    .enterFlash = BSP_FlashEnter,
    .leaveFlash = BSP_FlashLeave,
    .erasePage = BSP_FlashErasePage_Block,
    .programPage = BSP_FlashProgramPage_Block,
};

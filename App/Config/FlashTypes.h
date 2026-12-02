#ifndef CH32CLOCK_FLASH_TYPES_H
#define CH32CLOCK_FLASH_TYPES_H

#include <stdint.h>

/* 配置组件与平台共同遵守的单页访问约定，不引用任何实例或寄存器。 */
enum {
    CONFIG_PAGE_BYTES = 256,
    CONFIG_PAGE_WORDS = CONFIG_PAGE_BYTES / sizeof(uint32_t),
    CONFIG_VERSION_BYTES = 6,
};

/* 当前 CH32F/V20x 平台擦除后的字读值，见参考手册 32.5.7。 */
#define CONFIG_ERASED_WORD UINT32_C(0xE339E339)

typedef uint8_t ConfigStatus;
enum {
    CONFIG_OK = 0,
    CONFIG_NOT_FOUND,
    CONFIG_VERSION_MISMATCH,
    CONFIG_INVALID_ARGUMENT,
    CONFIG_ERASE_ERROR,
    CONFIG_PROGRAM_ERROR,
    CONFIG_VERIFY_ERROR,
    CONFIG_CHECK_ERROR,
};

/* 本访问现场由管理器持有，仅借用给平台接口保存和恢复。 */
typedef struct {
    uint32_t interruptState; // 原中断使能状态，仅由 enterFlash 保存、leaveFlash 恢复。
    uint32_t clockConfig; // 原系统时钟分频配置，仅由 enterFlash 保存、leaveFlash 恢复。
} ConfigFlashState;

#endif

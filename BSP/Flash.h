#ifndef CH32CLOCK_FLASH_H
#define CH32CLOCK_FLASH_H

#include "App/Config/FlashTypes.h"

/* 配置组件串行借用 Flash 控制器；访问前必须完成 144MHz 系统时钟初始化。
 * state 引用管理器持有的现场，必须成对进入/离开，期间不得调用业务或其他 Flash 使用者。 */
void BSP_FlashEnter(ConfigFlashState *state);
void BSP_FlashLeave(const ConfigFlashState *state);

/* 仅在上述保护区间调用；address 必须指向可用非零等待 Flash 中的 256B 对齐物理页。
 * 同步擦除完整页并核对擦除值，仅返回 CONFIG_OK 或 CONFIG_ERASE_ERROR。 */
ConfigStatus BSP_FlashErasePage_Block(uint32_t address);

/* words 借用完整 64 字 RAM 缓冲，调用期间必须保持不变，返回时归还且 Flash 必须空闲。
 * 目标页必须已经擦除；仅返回 CONFIG_OK 或 CONFIG_PROGRAM_ERROR，读回比较由组件负责。 */
ConfigStatus BSP_FlashProgramPage_Block(uint32_t address, const uint32_t *words);

#endif

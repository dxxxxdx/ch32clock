#include "Flash.h"
#include "ch32v20x.h"

/* 寄存器序列参照 CH32F/V20x_V30x_V31x 参考手册 32.5.5～32.5.7 和厂家快速页函数。
 * 本文件及所调用代码均随工程链接到前 32KB 零等待执行区。 */
enum {
    CH32_FLASH_WRITE_BUSY = 0x02U,
    CH32_INTERRUPT_ENABLE = 0x88U,
};

// ============================================================================
// Flash 同步等待，负责保持访问保护直到控制器结束当前动作。
// ============================================================================
// 本项目接受阻塞；若硬件始终不归还忙状态，必须停留此处，不恢复高频或中断。
static void waitFlash(uint32_t busyMask)
{
    while ((FLASH->STATR & busyMask) != 0U) { }
}

// ============================================================================
// Flash 保护入口，负责保存现场、屏蔽中断并将 HCLK 降到 36MHz。
// ============================================================================
// 1. 保存原中断状态并清除使能位；2. 保存原分频并设为 SYSCLK/4；3. 确认控制器空闲。
void BSP_FlashEnter(ConfigFlashState *state)
{
    // 1. 使用与厂家 __disable_irq 相同的 CSR 和掩码，保留原状态供归还。
    uint32_t interruptState;
    __asm__ volatile ("csrrc %0, 0x800, %1"
                      : "=r" (interruptState) : "r" (CH32_INTERRUPT_ENABLE) : "memory");
    state->interruptState = interruptState;
    // 2. 本项目 SYSCLK 固定为 144MHz，除以 4 后 HCLK 为 36MHz，不超过 Flash 的 60MHz 限制。
    state->clockConfig = RCC->CFGR0;
    RCC->CFGR0 = (state->clockConfig & ~RCC_HPRE) | RCC_HPRE_DIV4;
    __asm__ volatile ("fence iorw, iorw" ::: "memory");
    // 3. 读取配置前也必须确认 Flash 空闲，读取和擦写共用同一保护区间。
    waitFlash(FLASH_STATR_BSY | CH32_FLASH_WRITE_BUSY);
}

// ============================================================================
// Flash 保护出口，负责锁住控制器并恢复原时钟、原中断使能状态。
// ============================================================================
// 1. 等待空闲并清除操作标志、加锁；2. 恢复原时钟；3. 仅恢复进入前已使能的中断位。
void BSP_FlashLeave(const ConfigFlashState *state)
{
    // 1. 控制器由本组件独占；结束访问时普通模式和快速模式均加锁。
    waitFlash(FLASH_STATR_BSY | CH32_FLASH_WRITE_BUSY);
    FLASH->STATR = FLASH_STATR_EOP | FLASH_STATR_WRPRTERR | FLASH_STATR_PGERR;
    FLASH->CTLR |= FLASH_CTLR_FAST_LOCK | FLASH_CTLR_LOCK;
    // 2. 原分频在返回业务前恢复，不更改代表正常运行主频的 SystemCoreClock。
    RCC->CFGR0 = state->clockConfig;
    __asm__ volatile ("fence iorw, iorw" ::: "memory");
    // 3. 原来已经关中断的调用者保持关闭，不无条件开中断。
    __asm__ volatile ("csrs 0x800, %0"
                      : : "r" (state->interruptState & CH32_INTERRUPT_ENABLE) : "memory");
}

// ============================================================================
// 快速模式准备，负责按需解开两层锁并清除本次操作的历史状态。
// ============================================================================
// 仅由本文件的擦写入口调用；地址、缓冲及调用现场由组件与静态绑定保证。
static uint8_t unlockFlash(void)
{
    waitFlash(FLASH_STATR_BSY | CH32_FLASH_WRITE_BUSY);
    if ((FLASH->CTLR & FLASH_CTLR_LOCK) != 0U) {
        FLASH->KEYR = 0x45670123U;
        FLASH->KEYR = 0xCDEF89ABU;
    }
    if ((FLASH->CTLR & FLASH_CTLR_FAST_LOCK) != 0U) {
        FLASH->MODEKEYR = 0x45670123U;
        FLASH->MODEKEYR = 0xCDEF89ABU;
    }
    if ((FLASH->CTLR & (FLASH_CTLR_LOCK | FLASH_CTLR_FAST_LOCK)) != 0U) return 0U;
    FLASH->STATR = FLASH_STATR_EOP | FLASH_STATR_WRPRTERR | FLASH_STATR_PGERR;
    return 1U;
}

// ============================================================================
// 快速页擦除，负责同步擦除一个 256B 页并核对完整空白状态。
// ============================================================================
// 1. 解锁并启动页擦除；2. 等待结束、检查 EOP 和错误位；3. 按字核对擦除值。
ConfigStatus BSP_FlashErasePage_Block(uint32_t address)
{
    // 1. 不对地址做向下取整，调用者必须提供本配置区内已对齐的页地址。
    if (!unlockFlash()) return CONFIG_ERASE_ERROR;
    FLASH->CTLR |= FLASH_CTLR_PAGE_ER;
    FLASH->ADDR = address;
    FLASH->CTLR |= FLASH_CTLR_STRT;
    // 2. 必须等空闲后才能退出擦除模式，失败也不提前恢复现场。
    waitFlash(FLASH_STATR_BSY | CH32_FLASH_WRITE_BUSY);
    FLASH->CTLR &= ~FLASH_CTLR_PAGE_ER;
    uint32_t flags = FLASH->STATR;
    if ((flags & (FLASH_STATR_EOP | FLASH_STATR_WRPRTERR | FLASH_STATR_PGERR)) != FLASH_STATR_EOP) {
        return CONFIG_ERASE_ERROR;
    }
    __asm__ volatile ("fence iorw, iorw" ::: "memory");
    // 3. 空白状态采用手册规定的 0xE339E339，不使用常见的全 1 假设。
    const volatile uint32_t *words = (const volatile uint32_t *)(uintptr_t)address;
    for (uint32_t word = 0U; word < CONFIG_PAGE_WORDS; ++word) {
        if (words[word] != CONFIG_ERASED_WORD) return CONFIG_ERASE_ERROR;
    }
    return CONFIG_OK;
}

// ============================================================================
// 快速页写入，负责借用 RAM 页缓冲并同步提交完整 64 字。
// ============================================================================
// 1. 解锁并进入页编程模式；2. 每写一字等待 WRBSY；3. 启动整页编程并检查完成状态。
ConfigStatus BSP_FlashProgramPage_Block(uint32_t address, const uint32_t *words)
{
    // 1. words 仅在本次调用借用，组件已经构造好标识、版本、配置和 CRC。
    if (!unlockFlash()) return CONFIG_PROGRAM_ERROR;
    FLASH->CTLR |= FLASH_CTLR_PAGE_PG;
    waitFlash(FLASH_STATR_BSY | CH32_FLASH_WRITE_BUSY);
    // 2. 以 32 位访问逐字填入快速页缓冲，每个地址均由本页首地址递增得到。
    volatile uint32_t *destination = (volatile uint32_t *)(uintptr_t)address;
    for (uint32_t word = 0U; word < CONFIG_PAGE_WORDS; ++word) {
        destination[word] = words[word];
        waitFlash(CH32_FLASH_WRITE_BUSY);
    }
    // 3. 整页写入完成后退出编程模式；完整数据读回比较由组件负责。
    FLASH->CTLR |= FLASH_CTLR_PG_STRT;
    waitFlash(FLASH_STATR_BSY | CH32_FLASH_WRITE_BUSY);
    FLASH->CTLR &= ~FLASH_CTLR_PAGE_PG;
    uint32_t flags = FLASH->STATR;
    __asm__ volatile ("fence iorw, iorw" ::: "memory");
    return (flags & (FLASH_STATR_EOP | FLASH_STATR_WRPRTERR | FLASH_STATR_PGERR)) == FLASH_STATR_EOP ?
        CONFIG_OK : CONFIG_PROGRAM_ERROR;
}


//
// Created by dxxdx on 2026/12/2.
//

#include "PeripheralTest.h"
#include "ch32v20x.h"

/* 首尾页位于非零等待区，程序仍仅链接到前 32KB。
 * WR_BSY 和解锁密钥取自厂家 ch32v20x_flash.c。 */
enum {
    FLASH_TEST_PAGE_WORDS = 64,
    FLASH_TEST_WAIT_LIMIT = 4000000,
    FLASH_TEST_WRITE_BUSY = 0x02U,
};
static const uint32_t FlashTestAddresses[] = {0x08008000U, 0x08037F00U};

void peripheralTest(void)
{

}

/* 测试模块持有结果，volatile 保证调试器可观察每次状态和读回数据。 */
volatile PeripheralTestResult g_PeripheralTest;

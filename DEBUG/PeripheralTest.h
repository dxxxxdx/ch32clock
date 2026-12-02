//
// Created by dxxdx on 2026/12/2.
//

#ifndef CH32CLOCK_PERIPHERALTEST_H
#define CH32CLOCK_PERIPHERALTEST_H


#include <stdint.h>

enum {
    PERIPHERAL_TEST_NOT_RUN,
    PERIPHERAL_TEST_RUNNING,
    PERIPHERAL_TEST_PASSED,
    PERIPHERAL_TEST_UNLOCK_FAILED,
    PERIPHERAL_TEST_ERASE_FAILED,
    PERIPHERAL_TEST_PROGRAM_FAILED,
    PERIPHERAL_TEST_VERIFY_FAILED,
    PERIPHERAL_TEST_TIMEOUT,
};

typedef struct {
    uint8_t status; // 测试结果，仅由 peripheralTest 更新；取值见上方枚举。
    uint32_t address; // 当前操作地址；失败后保留出错地址。
    uint32_t expected; // 读回校验期望值，仅在校验阶段更新。
    uint32_t actual; // 读回数据，校验失败后保留现场。
    uint32_t flashStatus; // 最近一次操作后的 FLASH_STATR 快照。
} PeripheralTestResult;

extern volatile PeripheralTestResult g_PeripheralTest;

/* 仅在 SystemInit 后、外设初始化前调用一次；会覆盖 0x08008000 和
 * 0x08037F00 开始的两个 256B 页。超时后停留，供调试器检查现场。 */
void peripheralTest(void);

/* 调用者必须在包含本头文件前定义为 1 才开启；未定义或为 0 时不求值参数。 */
#ifndef DEBUG_PERIPHERALTEST_ENABLE
#define DEBUG_PERIPHERALTEST_ENABLE 0
#endif

#if DEBUG_PERIPHERALTEST_ENABLE
#define DEBUG_PERIPHERALTEST(...) peripheralTest(__VA_ARGS__)
#else
#define DEBUG_PERIPHERALTEST(...) ((void)0)
#endif

#endif //CH32CLOCK_PERIPHERALTEST_H

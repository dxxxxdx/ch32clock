//
// Created by dxxdx on 2026/12/2.
//

#include "InternalFlash.h"
#include <stddef.h>
#include <string.h>

typedef uint8_t ConfigPageState;
enum { CONFIG_PAGE_BLANK, CONFIG_PAGE_VALID, CONFIG_PAGE_DAMAGED, CONFIG_PAGE_OLD_VERSION };

/* 单次扫描的临时结果，不在实例中缓存；仅在本次受保护访问区间使用。 */
typedef struct {
    uint32_t latestSequence; // 当前版本最新有效页的序号。
    uint32_t oldestSequence; // 当前版本最旧有效页的序号。
    uint16_t latestPage; // 最新有效页索引，无有效页时为 CONFIG_PAGE_NONE。
    uint16_t oldestPage; // 最旧有效页索引，同序号时选择靠后的页以保留最新页。
    uint16_t blankPage; // 首个完整空白页索引，无空白页时为 CONFIG_PAGE_NONE。
    uint16_t reusablePage; // 首个损坏或旧版本页索引，无此类页时为 CONFIG_PAGE_NONE。
    ConfigStatus status; // 没有当前版本有效页时的读取失败原因。
} ConfigScan;

// ============================================================================
// 页地址换算，负责根据本实例唯一的区域起点定位物理页。
// ============================================================================
static uint32_t pageAddress(const ConfigManager *self, uint16_t page)
{
    return self->startAddress + (uint32_t)page * CONFIG_PAGE_BYTES;
}

// ============================================================================
// CRC32 计算，负责校验前 252B；同时供 Flash 读取和 RAM 写页构建使用。
// ============================================================================
// 每个字节按最低位优先处理，初值和最终异或均为 0xFFFFFFFF。
static uint32_t pageCrc(const volatile uint8_t *bytes)
{
    uint32_t crc = UINT32_MAX;
    for (uint32_t byte = 0U; byte < CONFIG_CRC_OFFSET; ++byte) {
        crc ^= bytes[byte];
        for (uint8_t bit = 0U; bit < 8U; ++bit) {
            uint32_t lowBit = crc & 1U;
            crc >>= 1U;
            if (lowBit != 0U) crc ^= UINT32_C(0xEDB88320);
        }
    }
    return crc ^ UINT32_MAX;
}

// ============================================================================
// 页分类，负责明确区分完整空白、损坏、旧版本和当前版本有效记录。
// ============================================================================
// 1. 逐字识别擦除值；2. 非空白页核对标识与 CRC；3. 最后比较六字节固件版本。
// 调用期间必须已经进入 Flash 保护区间，外部 Flash 内容一律先校验再使用。
static ConfigPageState inspectPage(const ConfigManager *self, uint32_t address)
{
    // 1. 仅当完整 64 字均为厂家规定的擦除值时，才把本页认作空白。
    const volatile uint32_t *words = (const volatile uint32_t *)(uintptr_t)address;
    uint32_t word = 0U;
    while (word < CONFIG_PAGE_WORDS && words[word] == CONFIG_ERASED_WORD) ++word;
    if (word == CONFIG_PAGE_WORDS) return CONFIG_PAGE_BLANK;

    // 2. 标识或 CRC 错误均属于损坏页，不与空白页混用。
    const volatile uint8_t *bytes = (const volatile uint8_t *)(uintptr_t)address;
    if (words[0] != CONFIG_PAGE_MAGIC ||
        words[CONFIG_CRC_OFFSET / sizeof(uint32_t)] != pageCrc(bytes)) {
        return CONFIG_PAGE_DAMAGED;
    }

    // 3. 只有当前固件的配置才能交给上层业务。
    for (uint8_t byte = 0U; byte < CONFIG_VERSION_BYTES; ++byte) {
        if (bytes[CONFIG_VERSION_OFFSET + byte] != self->version[byte]) {
            return CONFIG_PAGE_OLD_VERSION;
        }
    }
    return CONFIG_PAGE_VALID;
}

// ============================================================================
// 环形序号比较，负责在相邻记录跨 uint32_t 回绕时保持新旧顺序。
// ============================================================================
// 有效记录跨度小于 2^31；无符号减法的较小正半区表示 newer 在 older 之后。
static uint8_t sequenceAfter(uint32_t newer, uint32_t older)
{
    uint32_t distance = newer - older;
    return distance != 0U && distance < UINT32_C(0x80000000);
}

// ============================================================================
// 配置区扫描，负责计算读取页与下次保存目标，不维护额外的长期缓存。
// ============================================================================
// 1. 记录空白和可回收页；2. 对校验通过的当前版本记录比较最新、最旧序号。
// 本函数仅读取 Flash；损坏页的主动清理由 Check 负责。
static void scanRegion(const ConfigManager *self, ConfigScan *scan)
{
    *scan = (ConfigScan){
        .latestPage = CONFIG_PAGE_NONE,
        .oldestPage = CONFIG_PAGE_NONE,
        .blankPage = CONFIG_PAGE_NONE,
        .reusablePage = CONFIG_PAGE_NONE,
        .status = CONFIG_NOT_FOUND,
    };
    for (uint16_t page = 0U; page < CONFIG_PAGE_COUNT; ++page) {
        uint32_t address = pageAddress(self, page);
        ConfigPageState state = inspectPage(self, address);
        // 1. 空白页不算损坏；无有效记录时保留具体失败原因。
        if (state == CONFIG_PAGE_BLANK) {
            if (scan->blankPage == CONFIG_PAGE_NONE) scan->blankPage = page;
            continue;
        }
        if (state != CONFIG_PAGE_VALID) {
            if (scan->reusablePage == CONFIG_PAGE_NONE) scan->reusablePage = page;
            if (state == CONFIG_PAGE_DAMAGED) scan->status = CONFIG_VERIFY_ERROR;
            else if (scan->status == CONFIG_NOT_FOUND) scan->status = CONFIG_VERSION_MISMATCH;
            continue;
        }

        // 2. 序号来自已经通过标识、CRC 和版本检查的记录。
        uint32_t sequence = *(const volatile uint32_t *)(uintptr_t)
            (address + CONFIG_SEQUENCE_OFFSET);
        if (scan->latestPage == CONFIG_PAGE_NONE || sequenceAfter(sequence, scan->latestSequence)) {
            scan->latestPage = page;
            scan->latestSequence = sequence;
        }
        if (scan->oldestPage == CONFIG_PAGE_NONE || sequence == scan->oldestSequence ||
            sequenceAfter(scan->oldestSequence, sequence)) {
            scan->oldestPage = page;
            scan->oldestSequence = sequence;
        }
    }
    if (scan->latestPage != CONFIG_PAGE_NONE) scan->status = CONFIG_OK;
}

// ============================================================================
// 配置区检查，负责验证静态绑定并逐页清除损坏或旧版本记录。
// ============================================================================
// 1. 检查对齐、地址算术和引用；2. 在受保护区间清理异常页；3. 归还现场并维护结果。
ConfigStatus ConfigManager_Check(ConfigManager *self)
{
    // 1. 物理范围由平台绑定的编译期断言保证，此处只核对通用静态约束。
    if (self == NULL) return CONFIG_INVALID_ARGUMENT;
    if ((self->startAddress % CONFIG_PAGE_BYTES) != 0U ||
        self->startAddress > UINT32_MAX - (CONFIG_REGION_BYTES - 1U) ||
        self->version == NULL || self->enterFlash == NULL || self->leaveFlash == NULL ||
        self->erasePage == NULL || self->programPage == NULL) {
        self->status = CONFIG_INVALID_ARGUMENT;
        return self->status;
    }

    // 2. 仅处理本页错误，不因为一页损坏而擦掉其余有效记录。
    ConfigStatus result = CONFIG_OK;
    self->enterFlash(&self->flashState);
    for (uint16_t page = 0U; page < CONFIG_PAGE_COUNT; ++page) {
        uint32_t address = pageAddress(self, page);
        ConfigPageState state = inspectPage(self, address);
        if (state == CONFIG_PAGE_BLANK || state == CONFIG_PAGE_VALID) continue;
        if (self->erasePage(address) != CONFIG_OK ||
            inspectPage(self, address) != CONFIG_PAGE_BLANK) {
            result = CONFIG_ERASE_ERROR;
            break;
        }
        result = CONFIG_CHECK_ERROR;
    }
    // 3. Flash 已空闲，先归还平台现场，再向调用者报告本次结果。
    self->leaveFlash(&self->flashState);
    self->status = result;
    return result;
}

// ============================================================================
// 配置读取，负责刷新函数持有的静态结果区并归还只读配置指针。
// ============================================================================
// 1. 清零失败结果；2. 扫描并复制最新配置到 RAM；3. 恢复现场并维护读取状态。
// 调用前必须通过 Check 的静态绑定检查；结果仅借用到下一次 getUserConfig 调用。
const Preferences *getUserConfig(ConfigManager *self)
{
    // 1. 本函数独占结果区，所有调用共享；失败时全部字节保持为 0。
    static Preferences result;
    memset(&result, 0, sizeof(result));
    ConfigScan scan;
    self->enterFlash(&self->flashState);
    scanRegion(self, &scan);
    // 2. 仅在保护区间内访问 Flash，返回后业务只会读取 RAM。
    if (scan.latestPage != CONFIG_PAGE_NONE) {
        const volatile uint8_t *source = (const volatile uint8_t *)(uintptr_t)
            (pageAddress(self, scan.latestPage) + CONFIG_PAYLOAD_OFFSET);
        uint8_t *destination = (uint8_t *)&result;
        for (uint32_t byte = 0U; byte < CONFIG_DATA_BYTES; ++byte) destination[byte] = source[byte];
    }
    // 3. 归还中断与时钟现场，结果区由本函数持有，不归还给平台接口。
    self->leaveFlash(&self->flashState);
    self->status = scan.status;
    return &result;
}

// ============================================================================
// 配置保存，负责构建新记录、同步轮换物理页并验证完整写入结果。
// ============================================================================
// 1. 扫描并选择目标；2. 构建完整页；3. 擦除、写入、逐字比较；4. 归还现场并维护结果。
ConfigStatus ConfigManager_Save_Block(ConfigManager *self, const Preferences *data)
{
    // 1. 空白、可回收、最旧有效页依次选用，始终保护原最新有效页。
    ConfigScan scan;
    self->enterFlash(&self->flashState);
    scanRegion(self, &scan);
    uint16_t target = scan.blankPage;
    if (target == CONFIG_PAGE_NONE) target = scan.reusablePage;
    if (target == CONFIG_PAGE_NONE) target = scan.oldestPage;
    ConfigStatus result = CONFIG_VERIFY_ERROR;
    if (target == CONFIG_PAGE_NONE || target == scan.latestPage) goto finish;

    // 2. 缓冲仅由本实例持有；先复制全部配置，之后才允许擦除目标物理页。
    for (uint32_t word = 0U; word < CONFIG_PAGE_WORDS; ++word) self->WriteBuffer[word] = 0U;
    uint8_t *bytes = (uint8_t *)self->WriteBuffer;
    self->WriteBuffer[0] = CONFIG_PAGE_MAGIC;
    memcpy(&bytes[CONFIG_VERSION_OFFSET], self->version, CONFIG_VERSION_BYTES);
    self->WriteBuffer[CONFIG_SEQUENCE_OFFSET / sizeof(uint32_t)] =
        scan.latestPage == CONFIG_PAGE_NONE ? 1U : scan.latestSequence + 1U;
    memcpy(&bytes[CONFIG_PAYLOAD_OFFSET], data, CONFIG_DATA_BYTES);
    self->WriteBuffer[CONFIG_CRC_OFFSET / sizeof(uint32_t)] = pageCrc(bytes);

    // 3. 平台接口返回前必须空闲；任何失败均保留原最新记录，供下次读取使用。
    uint32_t address = pageAddress(self, target);
    result = self->erasePage(address);
    if (result != CONFIG_OK) goto finish;
    result = self->programPage(address, self->WriteBuffer);
    if (result != CONFIG_OK) goto finish;
    const volatile uint32_t *actual = (const volatile uint32_t *)(uintptr_t)address;
    for (uint32_t word = 0U; word < CONFIG_PAGE_WORDS; ++word) {
        if (actual[word] != self->WriteBuffer[word]) {
            result = CONFIG_VERIFY_ERROR;
            break;
        }
    }

finish:
    // 4. 无论成功或失败都归还平台现场，业务根据返回值主动决定是否重新读取。
    self->leaveFlash(&self->flashState);
    self->status = result;
    return result;
}

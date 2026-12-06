//
// Created by dxxdx on 2026/12/2.
//

#ifndef CH32CLOCK_INTERNALFLASH_H
#define CH32CLOCK_INTERNALFLASH_H

#include <stdint.h>

#include "App/Config/UserData.h"
#include "App/Config/FlashTypes.h"

/* 配置区使用连续 32 个 256B 页，共 8KiB；全部应用的存档共同参与轮换。 */
#define CONFIG_PAGE_COUNT 32U
/* 每页保存完整 160B 用户数据，由 10 个 16B 应用槽位组成。 */
#define CONFIG_DATA_BYTES USER_DATA_BYTES

enum {
    CONFIG_REGION_BYTES = CONFIG_PAGE_COUNT * CONFIG_PAGE_BYTES,
    CONFIG_VERSION_OFFSET = 4,
    CONFIG_SEQUENCE_OFFSET = 12,
    CONFIG_PAYLOAD_OFFSET = 16,
    CONFIG_CRC_OFFSET = 252,
    CONFIG_PAYLOAD_BYTES = CONFIG_CRC_OFFSET - CONFIG_PAYLOAD_OFFSET,
    CONFIG_PAGE_NONE = UINT16_MAX,
};

_Static_assert(CONFIG_PAGE_COUNT >= 2U && CONFIG_PAGE_COUNT < CONFIG_PAGE_NONE,
               "Config region must contain at least two addressable pages");
_Static_assert(CONFIG_DATA_BYTES > 0U && (uint32_t)CONFIG_DATA_BYTES <= (uint32_t)CONFIG_PAYLOAD_BYTES,
               "Config data must fit within the page payload");

/* 小端存储时为字符 CFG1，仅识别固定页协议，固件版本另用六字节时间表示。 */
#define CONFIG_PAGE_MAGIC UINT32_C(0x31474643)
_Static_assert(sizeof(UserData) == CONFIG_DATA_BYTES,
               "UserData must match CONFIG_DATA_BYTES");

/* 页协议：0～3 标识，4～9 版本，10～11 补零，12～15 序号，16～175 用户数据，176～251 补零，
 * 252～255 CRC32。CRC 采用反射多项式 0xEDB88320，初值及最终异或均为 0xFFFFFFFF，
 * 覆盖前 252B；页有效性依据标识和 CRC，不依赖擦除后读出的固定值。
 * 空白页要求完整 64 字均等于 CONFIG_ERASED_WORD；业务数据的取值范围由上层检查。 */

/*
 * ConfigManager 持有写页缓冲、平台访问现场和操作结果，仅引用固件版本常量及平台接口。
 * 平台接口负责中断、时钟和单页擦写；组件负责扫描、版本检查、CRC 及磨损均衡。
 * 业务层主动读取配置并更新自身状态，默认值和业务参数检查也由业务层负责。
 * 实例及全部引用必须在整个运行期间有效；所有接口仅由主循环串行调用，不可重入。
 */
typedef struct ConfigManager {
    const uint32_t startAddress; // 256B 对齐的区域首地址，后续 CONFIG_REGION_BYTES 由本实例独占，必须位于非零等待 Flash 中。
    const uint8_t *const version; // 引用固件的六字节构建版本，按年、月、日、时、分、秒顺序保存。
    uint32_t WriteBuffer[CONFIG_PAGE_WORDS]; // 本实例持有的 256B RAM 写页缓冲，仅由 Save_Block 构建，业务层不得写。
    ConfigFlashState flashState; // 本实例持有的平台访问现场，仅在 enterFlash/leaveFlash 期间借用。
    ConfigStatus status; // 最近一次公开接口的结果，仅由本组件的公开接口更新。
    void (*const enterFlash)(ConfigFlashState *state); // 保存现场并关中断、降频，保证 Flash 访问时钟不超过 60MHz。
    void (*const leaveFlash)(const ConfigFlashState *state); // Flash 空闲后恢复原时钟和原中断状态，不得无条件开中断。
    ConfigStatus (*const erasePage)(uint32_t address); // 同步擦除一个 256B 页，仅返回 CONFIG_OK 或 CONFIG_ERASE_ERROR。
    ConfigStatus (*const programPage)(uint32_t address, const uint32_t *words); // 同步写入完整 64 字，返回 CONFIG_OK 或 CONFIG_PROGRAM_ERROR。
} ConfigManager;

/* 平台接口约定：
 * 1. 组件通过内存映射直接读取 Flash，扫描、读回及擦写均位于 enterFlash/leaveFlash 之间。
 * 2. 擦写接口仅在该访问区间调用，代码及其调用链必须位于零等待执行区或 SRAM。
 * 3. erasePage/programPage 返回前 Flash 必须空闲；仍忙且无法完成时必须停留在平台故障路径。
 * 4. programPage 仅借用 words 指向的完整 256B 数据，返回时必须归还，不保留指针。
 * 5. 平台绑定必须在编译期保证配置区完全位于可用的非零等待 Flash 中。
 * 6. 这些接口不得调用业务层或修改保存源数据，Flash 控制器仅由本组件使用。
 */

//flash页共有三种状态：有效(校验通过），无效（校验失败/已损坏），空白

// ============================================================================
// 配置区检查，负责核对静态绑定并清理损坏或旧版本记录。
// ============================================================================
// 1. 核对地址对齐、区域末地址、版本引用和平台接口；静态实例准备后先调用一次。
// 2. 在受保护访问区间逐页检查标识、CRC 和版本，空白页及当前版本有效页保持原样。
// 3. 仅擦除损坏页或版本不匹配页；完成清理返回 CONFIG_CHECK_ERROR，正常返回 CONFIG_OK。
// 擦除失败返回 CONFIG_ERASE_ERROR，绑定错误返回 CONFIG_INVALID_ARGUMENT；不清除其他有效记录。
ConfigStatus ConfigManager_Check(ConfigManager *self);


// ============================================================================
// 配置读取，负责刷新函数内的静态 RAM 配置，并返回只读指针供业务层使用。
// ============================================================================
// 1. 在受保护访问区间内扫描各页，校验标识、CRC 和六字节版本，并选择最新有效记录；
// 2. 将完整 160B 用户数据读取到函数内 static UserData 结果区，读取完成后归还访问现场；
// 3. 成功时更新 status 为 CONFIG_OK；失败时将结果区全部字节清零，并由 status 保留失败原因。
// 返回值始终指向该静态 RAM 结果区，不返回 Flash 地址或栈上对象的地址。
// 全零也是合法用户数据，必须通过 status 区分读取失败；各应用自行决定槽位默认值。
// 所有调用共享同一结果区，下次调用会覆盖其内容；业务层不得修改或跨调用保留旧快照。
const UserData *getUserData(ConfigManager *self);


// ============================================================================
// 配置保存，负责选择轮换页、构建完整记录并同步擦写验证。
// ============================================================================
// 1. 扫描全部页，目标优先为空白页，其次为损坏/旧版本页，最后为最旧有效页。
// 2. 在本实例 WriteBuffer 中构建标识、版本、最新序号加一、配置和 CRC；无有效记录时序号为 1。
// 3. 擦除目标页、写入完整 256B，再逐字读回比较；新记录确认前保留原最新有效页。
// 序号按无符号差值比较，允许 UINT32_MAX 回绕到 0；有效记录的序号跨度必须小于 2^31。
// Check 必须先完成静态绑定检查；self 和 userData 必须有效，源数据必须包含完整 160B。
// 仅在本次调用期间借用源配置，不保留指针；调用者必须依据返回值判断保存是否成功。
ConfigStatus ConfigManager_Save_Block(ConfigManager *self, const UserData *userData);

#endif //CH32CLOCK_INTERNALFLASH_H

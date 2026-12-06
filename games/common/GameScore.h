#ifndef CH32CLOCK_GAME_SCORE_H
#define CH32CLOCK_GAME_SCORE_H

#include "App/app.h"
#include <string.h>

enum { GAME_SCORE_MAX = 99999U };

/* 同一布局分别用于两个应用的独占槽位，magic 由各应用指定，禁止跨游戏解释存档。 */
typedef struct {
    uint32_t magic; // 偏移 0～3：应用独有的最高分存档格式标识。
    uint32_t best; // 偏移 4～7：已经完成结算的最高分，范围为 0～99999。
    uint8_t reserved[8]; // 偏移 8～15：本格式保留字节，保存时统一清零。
} GameScoreRecord;

/* 本状态由各游戏聚合到共享 App RAM，重开一局时必须保留。 */
typedef struct {
    uint32_t best; // 已加载或已结算的最高分，保存失败时仍保留本次纪录。
    uint32_t savedBest; // 最近一次确认已在 Flash 中的最高分，用于跳过重复提交。
    uint8_t saveFailed; // 最近一次加载或提交失败的标志位，成功重试后清零。
} GameScore;

_Static_assert(sizeof(GameScoreRecord) == sizeof(AppData), "Score record must occupy one AppData slot");
_Static_assert(offsetof(GameScoreRecord, best) == 4U, "Best score must begin at byte four");
_Static_assert(offsetof(GameScoreRecord, reserved) == 8U, "Reserved bytes must begin at byte eight");

// ============================================================================
// 存档解释，负责检查应用标识及分数范围，拒绝全零、其他游戏及越界记录。
// ============================================================================
static inline uint8_t GameScore_Decode(const AppData *data, uint32_t magic, uint32_t *best)
{
    GameScoreRecord record;
    memcpy(&record, data->data, sizeof(record));
    if (record.magic != magic || record.best > GAME_SCORE_MAX) return 0U;
    *best = record.best;
    return 1U;
}

// ============================================================================
// 最高分加载，负责在进入应用时读取自己的槽位，空槽或格式不匹配时从零开始。
// ============================================================================
// 仅 init 调用；读取失败保留零值并提示错误，不写入默认记录。
static inline void GameScore_Load(GameScore *self, uint32_t magic)
{
    self->best = self->savedBest = 0U;
    AppData data;
    OS_RESULT result = OSI.loadAppData(&data);
    self->saveFailed = result == OS_ERROR;
    if (result == OS_ACCEPT && GameScore_Decode(&data, magic, &self->best) != 0U)
        self->savedBest = self->best;
}

// ============================================================================
// 纪录显示值，负责在本局已超过历史纪录时显示本局分数，不在局内提交 Flash。
// ============================================================================
static inline uint32_t GameScore_Best(const GameScore *self, uint32_t score)
{
    return score > self->best ? score : self->best;
}

// ============================================================================
// 本局结算，负责合并本局最高分，只有超过已保存纪录才同步写入本应用槽位。
// ============================================================================
// 1. 保留本局纪录；2. 写前重读并比较，避免先前读取失败后用低分覆盖已有纪录；3. 按需提交。
// 仅在游戏结束、失败后的手动重试或正常退出时调用，不允许每轮 service 自动重试。
// 保存失败保留 best 和错误标志，savedBest 不冒充写入成功；新一局仍须保留本对象。
static inline OS_RESULT GameScore_FinishRound(GameScore *self, uint32_t magic, uint32_t score)
{
    // 1. 分数来自游戏自身；只保留显示范围内的值，未破纪录直接归还，不读取或写入 Flash。
    if (score > GAME_SCORE_MAX) score = GAME_SCORE_MAX;
    if (score > self->best) self->best = score;
    if (self->best <= self->savedBest) return OS_ACCEPT;

    // 2. OS_REJECT 表示尚无整块存档；OS_ERROR 不允许继续保存，留待下次结算节点重试。
    AppData data;
    OS_RESULT result = OSI.loadAppData(&data);
    if (result == OS_ERROR) {
        self->saveFailed = 1U;
        return result;
    }
    uint32_t storedBest;
    if (result == OS_ACCEPT && GameScore_Decode(&data, magic, &storedBest) != 0U) {
        self->savedBest = storedBest;
        if (storedBest > self->best) self->best = storedBest;
    }
    if (self->best <= self->savedBest) {
        self->saveFailed = 0U;
        return OS_ACCEPT;
    }

    // 3. 管理器只合并当前游戏槽位，其他 App 的预设、系统设置及纪录均由管理器保留。
    GameScoreRecord record = {.magic = magic, .best = self->best};
    memcpy(data.data, &record, sizeof(record));
    result = OSI.saveAppData_Block(&data);
    self->saveFailed = result != OS_ACCEPT;
    if (result == OS_ACCEPT) self->savedBest = self->best;
    return result;
}

#endif //CH32CLOCK_GAME_SCORE_H

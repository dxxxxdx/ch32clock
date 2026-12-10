#include "Flight.h"
#include "FlightAssets.h"
#include "games/common/GameDraw.h"
#include "games/common/GameScore.h"

#define FLIGHT_SCORE_MAGIC UINT32_C(0x31544C46) // 小端存储为 FLT1。

enum {
    STEP_TICKS = 4U,
    FRAME_TICKS = 8U,
    MAX_ELAPSED_TICKS = STEP_TICKS * 4U,
    BULLET_COUNT = 6U,
    ENEMY_COUNT = 4U,
    SHIP_WIDTH = 11U,
    SHIP_HEIGHT = 9U,
    SHIP_Y = 53U,
    ENEMY_WIDTH = 11U,
    ENEMY_HEIGHT = 8U,
    SHIP_PIXELS_PER_DETENT = 2U,
    ENEMY_START_Y = 10U,
    ENEMY_SPEED_BASE_Q8 = 64U,
    ENEMY_SPEED_RANK_Q8 = 16U,
    ENEMY_SPAWN_STEPS = 70U,
    ENEMY_SPAWN_RANK_STEPS = 10U,
    RANK_SCORE = 300U,
};

/* 敌机难度按 500ms 判断预算及旋钮操作余量估算；玩家直接按旋转格数移动，每格 2px。
 * 游戏不对玩家设置移动速度上限，不积压输入目标，转动后在本轮 service 提交画面。
 * 敌机每 20ms 前进 64/80/96 个 Q8 单位，即 12.5/15.625/18.75px/s。
 * 从 y=10 到首次可能碰撞的 y=46 共 36px，按物理步计算约有 2.88/2.32/1.92s。
 * 出怪间隔为 1.4/1.2/1.0s；升档每需 300 分，保留足够观察和连续调整时间。 */

typedef struct {
    int16_t x; // 子弹横坐标，由发射时的机头位置决定。
    int16_t y; // 子弹顶端纵坐标，每步向上移动。
    uint8_t active; // 槽位正在使用的标志位，命中或离屏后清零。
} Bullet;

typedef struct {
    int16_t x; // 敌机左侧横坐标，生成时随机选择。
    int16_t yQ8; // 敌机顶端纵坐标，单位为 1/256 像素，允许低于一像素每步的下降速度。
    uint8_t health; // 剩余耐久，普通敌机为一，装甲敌机为二。
    uint8_t active; // 槽位正在使用的标志位，击毁或离屏后清零。
} Enemy;

/* 全部运行状态通过 tp 位于共享 App RAM，不另行持有显存或动态分配对象。 */
typedef struct {
    uint32_t score; // 当前局得分，显示上限为 99999。
    uint32_t random; // 本局随机序列，仅由生成敌机时推进。
    GameScore highScore; // 本应用持有的纪录及保存结果，重开一局时保留。
    Bullet bullets[BULLET_COUNT]; // 本局持有的固定子弹池。
    Enemy enemies[ENEMY_COUNT]; // 本局持有的固定敌机池。
    int16_t shipX; // 玩家飞机左侧横坐标，由旋转回调直接调整并限制在屏幕内。
    uint16_t stepTicks; // 尚未处理的物理节拍，单次最多补四步。
    uint16_t frameTicks; // 距上次常规绘图经过的节拍。
    uint16_t worldSteps; // 本局物理步数，供星点滚动使用。
    uint8_t fireDelay; // 距下次自动发射剩余的物理步数。
    uint8_t spawnDelay; // 距下次生成敌机剩余的物理步数。
    uint8_t lives; // 玩家剩余生命，漏敌或碰撞时减少。
    uint8_t invulnerable; // 碰撞后的无敌剩余步数，期间飞机闪烁。
    uint8_t blastX; // 最近一次爆炸中心横坐标。
    uint8_t blastY; // 最近一次爆炸中心纵坐标。
    uint8_t blastSteps; // 爆炸动画剩余步数。
    uint8_t gameOver; // 本局结束标志位，重开时清零。
    uint8_t paused; // 暂停标志位，单击切换。
    uint8_t dirty; // 输入或关键事件需要立即重绘的标志位。
} FlightState;

_Static_assert(sizeof(FlightState) % 4U == 0U, "Flight RAM must be word aligned");
_Static_assert(sizeof(FlightState) <= 256U, "Flight state must fit in 256 bytes");

// ============================================================================
// 本局重置，负责归还对象池并准备三条生命，保留已加载纪录及尚未成功保存的纪录。
// ============================================================================
static void resetGame(FlightState *self)
{
    for (uint8_t index = 0U; index < BULLET_COUNT; ++index) self->bullets[index].active = 0U;
    for (uint8_t index = 0U; index < ENEMY_COUNT; ++index) self->enemies[index].active = 0U;
    self->score = 0U;
    uint32_t seed = OSI.getRandom() + OSI.getSysTick5ms() + UINT32_C(0x6D2B79F5);
    seed ^= seed << 13U;
    seed ^= seed >> 17U;
    seed ^= seed << 5U;
    self->random = seed | 1U;
    self->shipX = (OS_DISPLAY_WIDTH - SHIP_WIDTH) / 2U;
    self->stepTicks = self->frameTicks = self->worldSteps = 0U;
    self->fireDelay = 1U;
    self->spawnDelay = 50U;
    self->lives = 3U;
    self->invulnerable = self->blastSteps = 0U;
    self->gameOver = self->paused = 0U;
    self->dirty = 1U;
    (void)OSI.buzzerStop();
}

// ============================================================================
// 随机序列推进，负责生成敌机位置及装甲标志，不使用标准库随机状态。
// ============================================================================
static uint32_t nextRandom(FlightState *self)
{
    uint32_t value = self->random;
    value ^= value << 13U;
    value ^= value >> 17U;
    value ^= value << 5U;
    self->random = value;
    return value;
}

// ============================================================================
// 玩家受损，负责减少生命、安排闪烁及结束提示，音量采用系统默认值。
// ============================================================================
static void damagePlayer(FlightState *self)
{
    if (self->lives == 0U) return;
    --self->lives;
    self->invulnerable = 30U;
    self->dirty = 1U;
    if (self->lives == 0U) self->gameOver = 1U;
    (void)OSI.buzzerPlay(BUZZER_TONE_C4, OS_USE_DEFAULT, self->gameOver != 0U ? 60U : 20U);
}

// ============================================================================
// 自动射击，负责借用一个空闲子弹槽，并从当前机头位置开始向上发射。
// ============================================================================
static void fire(FlightState *self)
{
    for (uint8_t index = 0U; index < BULLET_COUNT; ++index) {
        Bullet *bullet = &self->bullets[index];
        if (bullet->active != 0U) continue;
        bullet->x = (int16_t)(self->shipX + SHIP_WIDTH / 2U);
        bullet->y = SHIP_Y - 3U;
        bullet->active = 1U;
        return;
    }
}

// ============================================================================
// 敌机生成，负责借用空闲槽并按得分逐渐加入双耐久敌机。
// ============================================================================
static void spawnEnemy(FlightState *self)
{
    for (uint8_t index = 0U; index < ENEMY_COUNT; ++index) {
        Enemy *enemy = &self->enemies[index];
        if (enemy->active != 0U) continue;
        uint32_t value = nextRandom(self);
        enemy->x = (int16_t)(2U + value % (OS_DISPLAY_WIDTH - ENEMY_WIDTH - 3U));
        enemy->yQ8 = ENEMY_START_Y * 256U;
        enemy->health = self->score >= 100U && (value & 3U) == 0U ? 2U : 1U;
        enemy->active = 1U;
        return;
    }
}

// ============================================================================
// 子弹命中判定，负责归还子弹、减少敌机耐久，并在击毁时更新得分及爆炸。
// ============================================================================
static void collideBullets(FlightState *self)
{
    for (uint8_t shot = 0U; shot < BULLET_COUNT; ++shot) {
        Bullet *bullet = &self->bullets[shot];
        if (bullet->active == 0U) continue;
        for (uint8_t index = 0U; index < ENEMY_COUNT; ++index) {
            Enemy *enemy = &self->enemies[index];
            if (enemy->active == 0U || GameDraw_Overlap(bullet->x, bullet->y, 1U, 3U,
                enemy->x, (int16_t)(enemy->yQ8 / 256), ENEMY_WIDTH, ENEMY_HEIGHT) == 0U) continue;
            bullet->active = 0U;
            if (--enemy->health == 0U) {
                enemy->active = 0U;
                self->score += 10U;
                if (self->score > GAME_SCORE_MAX) self->score = GAME_SCORE_MAX;
                self->blastX = (uint8_t)(enemy->x + ENEMY_WIDTH / 2U);
                self->blastY = (uint8_t)(enemy->yQ8 / 256 + ENEMY_HEIGHT / 2U);
                self->blastSteps = 6U;
                self->dirty = 1U;
                (void)OSI.buzzerPlay(BUZZER_TONE_C6, OS_USE_DEFAULT, 4U);
            }
            break;
        }
    }
}

// ============================================================================
// 单步业务，负责推进子弹、敌机、碰撞和自动生成，每步对应 20ms。
// ============================================================================
// 1. 移动物体；2. 先处理射击命中再处理玩家受损；3. 推进发射和生成间隔。
static void stepGame(FlightState *self)
{
    ++self->worldSteps;
    if (self->invulnerable != 0U) --self->invulnerable;
    if (self->blastSteps != 0U) --self->blastSteps;
    uint32_t rank = self->score / RANK_SCORE;
    if (rank > 2U) rank = 2U;

    // 1. 子弹离屏后归还，敌机使用 Q8 缓慢下降；玩家位置已由输入回调直接更新。
    for (uint8_t index = 0U; index < BULLET_COUNT; ++index) {
        Bullet *bullet = &self->bullets[index];
        if (bullet->active == 0U) continue;
        bullet->y -= 4;
        if (bullet->y <= 9) bullet->active = 0U;
    }
    for (uint8_t index = 0U; index < ENEMY_COUNT; ++index) {
        if (self->enemies[index].active != 0U)
            self->enemies[index].yQ8 += (int16_t)(ENEMY_SPEED_BASE_Q8 + rank * ENEMY_SPEED_RANK_Q8);
    }

    // 2. 击毁优先于碰撞；漏敌同样扣除生命，碰撞无敌不屏蔽漏敌惩罚。
    collideBullets(self);
    for (uint8_t index = 0U; index < ENEMY_COUNT; ++index) {
        Enemy *enemy = &self->enemies[index];
        if (enemy->active == 0U) continue;
        int16_t y = (int16_t)(enemy->yQ8 / 256);
        if (y >= GAME_SCREEN_HEIGHT) {
            enemy->active = 0U;
            damagePlayer(self);
        } else if (self->invulnerable == 0U && GameDraw_Overlap(self->shipX, SHIP_Y,
                   SHIP_WIDTH, SHIP_HEIGHT, enemy->x, y, ENEMY_WIDTH, ENEMY_HEIGHT) != 0U) {
            enemy->active = 0U;
            damagePlayer(self);
        }
        if (self->gameOver != 0U) return;
    }

    // 3. 定长槽位耗尽时跳过本次生成，不扩大对象池或阻塞等待。
    if (self->fireDelay != 0U) --self->fireDelay;
    if (self->fireDelay == 0U) {
        fire(self);
        self->fireDelay = 6U;
    }
    if (self->spawnDelay != 0U) --self->spawnDelay;
    if (self->spawnDelay == 0U) {
        spawnEnemy(self);
        self->spawnDelay = (uint8_t)(ENEMY_SPAWN_STEPS - rank * ENEMY_SPAWN_RANK_STEPS);
    }
}

// ============================================================================
// 游戏绘制，负责显示本局/最高分、生命、星空和飞机，最后统一提交后台画面。
// ============================================================================
static OS_RESULT draw(FlightState *self)
{
    OS_RESULT result = OSI.clearBuffer();
    if (result != OS_ACCEPT) return result;
    uint8_t *pixels = OSI.getFrameBuffer();
    for (uint8_t star = 0U; star < 12U; ++star) {
        int16_t x = (int16_t)((star * 37U + 11U) % OS_DISPLAY_WIDTH);
        int16_t y = (int16_t)(11U + (star * 13U + self->worldSteps / 2U) % 52U);
        GameDraw_Pixel(pixels, x, y);
    }
    GameDraw_Fill(pixels, 0, 9, OS_DISPLAY_WIDTH, 1, 1U);
    for (uint8_t index = 0U; index < BULLET_COUNT; ++index) {
        const Bullet *bullet = &self->bullets[index];
        if (bullet->active != 0U) GameDraw_Fill(pixels, bullet->x, bullet->y, 1, 3, 1U);
    }
    for (uint8_t index = 0U; index < ENEMY_COUNT; ++index) {
        const Enemy *enemy = &self->enemies[index];
        if (enemy->active != 0U)
            GameDraw_Sprite(pixels, enemy->x, (int16_t)(enemy->yQ8 / 256),
                            enemy->health > 1U ? ArmoredRows : EnemyRows,
                            ENEMY_WIDTH, ENEMY_HEIGHT);
    }
    if (self->lives != 0U && (self->invulnerable / 3U & 1U) == 0U)
        GameDraw_Sprite(pixels, self->shipX, SHIP_Y, PlayerRows, SHIP_WIDTH, SHIP_HEIGHT);
    if (self->blastSteps != 0U) {
        int16_t radius = (int16_t)(7U - self->blastSteps);
        for (int16_t offset = (int16_t)-radius; offset <= radius; ++offset) {
            GameDraw_Pixel(pixels, (int16_t)(self->blastX + offset), self->blastY);
            GameDraw_Pixel(pixels, self->blastX, (int16_t)(self->blastY + offset));
        }
    }
    // S 为本局分数，H 为最高分，L 为生命；末尾 ! 表示纪录读取或保存未成功。
    char hud[] = "S:00000 H:00000 L:0 ";
    GameDraw_Digits(&hud[2], self->score, 5U);
    GameDraw_Digits(&hud[10], GameScore_Best(&self->highScore, self->score), 5U);
    hud[18] = (char)('0' + self->lives);
    hud[19] = self->highScore.saveFailed != 0U ? '!' : ' ';
    result = OSI.setString(0U, hud, (uint8_t)(sizeof(hud) - 1U));
    if (result != OS_ACCEPT) return result;
    if (self->gameOver != 0U || self->paused != 0U) {
        result = GameDraw_Panel(pixels, self->gameOver != 0U ? "GAME OVER" : "PAUSED",
                               self->gameOver != 0U ? "Click: retry" : "Click: resume");
        if (result != OS_ACCEPT) return result;
    }
    if (self->highScore.saveFailed != 0U && self->gameOver != 0U) {
        result = GameDraw_Centered(7U, "Record save failed");
        if (result != OS_ACCEPT) return result;
    }
    result = OSI.flush();
    if (result == OS_ACCEPT) self->dirty = 0U;
    return result;
}

// ============================================================================
// 飞机位置调整，负责按每格两个像素立即响应旋转量，仅限制机身不能越过屏幕边缘。
// ============================================================================
static void movePlayer(int32_t steps)
{
    FlightState *self = App_GetMemory();
    if (self->gameOver != 0U || self->paused != 0U) return;
    int32_t x = self->shipX + steps * (int32_t)SHIP_PIXELS_PER_DETENT;
    if (x < 1) x = 1;
    if (x > OS_DISPLAY_WIDTH - SHIP_WIDTH - 1) x = OS_DISPLAY_WIDTH - SHIP_WIDTH - 1;
    if (self->shipX != x) {
        self->shipX = (int16_t)x;
        self->dirty = 1U;
    }
}

// ============================================================================
// 正转回调，负责向右移动玩家飞机。
// ============================================================================
static void onForward(uint16_t steps)
{
    movePlayer((int32_t)steps);
}

// ============================================================================
// 反转回调，负责向左移动玩家飞机。
// ============================================================================
static void onReverse(uint16_t steps)
{
    movePlayer(-(int32_t)steps);
}

// ============================================================================
// 单击回调，负责暂停或继续，结束后单击重开；长按手势不会同时触发单击。
// ============================================================================
static void onClick(void)
{
    FlightState *self = App_GetMemory();
    if (self->gameOver != 0U) {
        // 仅重试先前失败的纪录提交，已经保存的同分不会再次写 Flash。
        (void)GameScore_FinishRound(&self->highScore, FLIGHT_SCORE_MAGIC, self->score);
        resetGame(self);
    } else {
        self->paused ^= 1U;
        self->stepTicks = self->frameTicks = 0U;
        self->dirty = 1U;
        (void)OSI.buzzerStop();
    }
}

// ============================================================================
// 长按回调，负责提交返回 Root 的切换请求。
// ============================================================================
static void onLongPress(void)
{
    (void)OSI.requestSwitch(0U);
}

// ============================================================================
// 游戏初始化，负责重置共享运行区中的本局状态并提交首帧。
// ============================================================================
static OS_RESULT init(void)
{
    FlightState *self = App_GetMemory();
    GameScore_Load(&self->highScore, FLIGHT_SCORE_MAGIC);
    resetGame(self);
    return draw(self);
}

// ============================================================================
// 游戏主循环服务，负责有界补步和约 25 帧绘图，每轮都及时归还管理器。
// ============================================================================
// 每次最多接纳 80ms、补四个 20ms 物理步；暂停或结束时仅处理输入引起的重绘。
static void service(uint32_t elapsedTicks)
{
    FlightState *self = App_GetMemory();
    uint8_t wasGameOver = self->gameOver;
    if (self->paused != 0U || self->gameOver != 0U) {
        self->stepTicks = self->frameTicks = 0U;
    } else {
        if (elapsedTicks > MAX_ELAPSED_TICKS) elapsedTicks = MAX_ELAPSED_TICKS;
        self->stepTicks = (uint16_t)(self->stepTicks + elapsedTicks);
        self->frameTicks = (uint16_t)(self->frameTicks + elapsedTicks);
        while (self->stepTicks >= STEP_TICKS && self->gameOver == 0U) {
            self->stepTicks -= STEP_TICKS;
            stepGame(self);
        }
        if (self->frameTicks >= FRAME_TICKS) {
            self->frameTicks %= FRAME_TICKS;
            self->dirty = 1U;
        }
    }
    // 只在本局首次结束的边沿结算，不在结束画面的主循环中反复写入或自动重试。
    if (wasGameOver == 0U && self->gameOver != 0U)
        (void)GameScore_FinishRound(&self->highScore, FLIGHT_SCORE_MAGIC, self->score);
    if (self->dirty != 0U) (void)draw(self);
}

// ============================================================================
// 正常退出，负责将主动结束的一局结算，保存失败时保留游戏供再次尝试。
// ============================================================================
static OS_RESULT exitApp(void)
{
    FlightState *self = App_GetMemory();
    OS_RESULT result = GameScore_FinishRound(&self->highScore, FLIGHT_SCORE_MAGIC, self->score);
    self->dirty = 1U;
    return result;
}

static const AppImage Image = {.ramSize = sizeof(FlightState)};

const AppDescriptor g_FlightApp = {
    .name = "Air Battle",
    .Logo = &FlightLogo,
    .image = &Image,
    .ops = {.init = init, .service = service, .exit = exitApp},
    .input = {
        .onForward = onForward,
        .onReverse = onReverse,
        .onClick = onClick,
        .onLongPress = onLongPress,
    },
};

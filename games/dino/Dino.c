#include "Dino.h"
#include "DinoAssets.h"
#include "games/common/GameDraw.h"
#include "games/common/GameScore.h"

#define DINO_SCORE_MAGIC UINT32_C(0x314E4944) // 小端存储为 DIN1。

enum {
    STEP_TICKS = 4U,
    FRAME_TICKS = 8U,
    MAX_ELAPSED_TICKS = STEP_TICKS * 4U,
    OBSTACLE_COUNT = 3U,
    DINO_X = 18U,
    DINO_WIDTH = 16U,
    DINO_HEIGHT = 16U,
    GROUND_Y = 55U,
    JUMP_VELOCITY_Q8 = 1024,
    GRAVITY_Q8 = 80,
};

typedef struct {
    int16_t x; // 障碍物左侧横坐标，每步向左移动，允许暂时位于屏外。
    uint8_t width; // 仙人掌碰撞框宽度，生成时确定。
    uint8_t height; // 仙人掌碰撞框高度，生成时确定。
    uint8_t active; // 槽位正在使用的标志位，完全离屏后清零。
} Obstacle;

/* 使用定点数推进跳跃，不依赖浮点运算，全部状态仅位于当前 App 的共享 RAM。 */
typedef struct {
    uint32_t distance; // 本局累计跑动像素数，除以十得到显示得分。
    uint32_t random; // 本局随机序列，用于障碍形态和间距。
    GameScore highScore; // 本应用持有的纪录及保存结果，重开一局时必须保留。
    Obstacle obstacles[OBSTACLE_COUNT]; // 本局持有的固定障碍池。
    int16_t heightQ8; // 恐龙脚底离地高度，单位为 1/256 像素。
    int16_t velocityQ8; // 本步竖直速度，正数向上，落地后清零。
    uint16_t stepTicks; // 尚未处理的物理节拍，每次最多补四步。
    uint16_t frameTicks; // 距上次常规绘图经过的节拍。
    uint16_t spawnGap; // 距生成下一障碍还需跑动的像素数。
    uint16_t worldSteps; // 本局物理步数，用于交替两帧跑步动作。
    uint8_t gameOver; // 碰撞后置一，按下重开。
    uint8_t dirty; // 跳跃或碰撞需要立即重绘的标志位。
} DinoState;

_Static_assert(sizeof(DinoState) % 4U == 0U, "Dino RAM must be word aligned");
_Static_assert(sizeof(DinoState) <= 128U, "Dino state must fit in 128 bytes");

// ============================================================================
// 本局重置，负责归还障碍池并复位地面位置，保留历史纪录和先前保存失败的纪录。
// ============================================================================
static void resetGame(DinoState *self)
{
    for (uint8_t index = 0U; index < OBSTACLE_COUNT; ++index) self->obstacles[index].active = 0U;
    self->distance = 0U;
    uint32_t seed = OSI.getRandom() + OSI.getSysTick5ms() + UINT32_C(0xA341316C);
    seed ^= seed << 13U;
    seed ^= seed >> 17U;
    seed ^= seed << 5U;
    self->random = seed | 1U;
    self->heightQ8 = self->velocityQ8 = 0;
    self->stepTicks = self->frameTicks = self->worldSteps = 0U;
    self->spawnGap = 70U;
    self->gameOver = 0U;
    self->dirty = 1U;
    (void)OSI.buzzerStop();
}

// ============================================================================
// 本局分数换算，负责统一显示和存档使用的距离得分，避免两种结算口径。
// ============================================================================
static uint32_t currentScore(const DinoState *self)
{
    uint32_t score = self->distance / 10U;
    return score > GAME_SCORE_MAX ? GAME_SCORE_MAX : score;
}

// ============================================================================
// 随机序列推进，负责产生下一障碍的形态和安全间距。
// ============================================================================
static uint32_t nextRandom(DinoState *self)
{
    uint32_t value = self->random;
    value ^= value << 13U;
    value ^= value >> 17U;
    value ^= value << 5U;
    self->random = value;
    return value;
}

// ============================================================================
// 障碍生成，负责在右侧生成一株大小不同的仙人掌，并按速度保留落地间隔。
// ============================================================================
static void spawnObstacle(DinoState *self, uint8_t speed)
{
    uint32_t value = nextRandom(self);
    for (uint8_t index = 0U; index < OBSTACLE_COUNT; ++index) {
        Obstacle *obstacle = &self->obstacles[index];
        if (obstacle->active != 0U) continue;
        obstacle->x = OS_DISPLAY_WIDTH;
        obstacle->width = (value & 1U) != 0U ? 11U : 7U;
        obstacle->height = (value & 1U) != 0U ? 20U : 14U;
        obstacle->active = 1U;
        break;
    }
    // 一次完整跳跃约 27 步，额外保留机身宽度及余量，避免生成必撞的连续障碍。
    self->spawnGap = (uint16_t)(speed * 28U + 36U + value % 48U);
}

// ============================================================================
// 单步业务，负责推进定点跳跃、跑动距离、障碍物及碰撞，每步对应 20ms。
// ============================================================================
// 1. 积分竖直位置；2. 移动并检查障碍；3. 根据跑动距离生成后续障碍。
static void stepGame(DinoState *self)
{
    ++self->worldSteps;
    uint32_t rank = self->distance / 1500U;
    if (rank > 2U) rank = 2U;
    uint8_t speed = (uint8_t)(2U + rank);
    self->distance += speed;

    // 1. 起跳后先更新高度再施加重力；落地不继续积累负速度，也不会因按钮按住而连跳。
    if (self->heightQ8 != 0 || self->velocityQ8 != 0) {
        self->heightQ8 = (int16_t)(self->heightQ8 + self->velocityQ8);
        self->velocityQ8 = (int16_t)(self->velocityQ8 - GRAVITY_Q8);
        if (self->heightQ8 <= 0) self->heightQ8 = self->velocityQ8 = 0;
    }

    // 2. 碰撞框略收进恐龙尾巴与头部外沿，降低轮廓空白造成的误判。
    int16_t top = (int16_t)(GROUND_Y - DINO_HEIGHT - self->heightQ8 / 256);
    for (uint8_t index = 0U; index < OBSTACLE_COUNT; ++index) {
        Obstacle *obstacle = &self->obstacles[index];
        if (obstacle->active == 0U) continue;
        obstacle->x -= speed;
        if (obstacle->x + obstacle->width <= 0) {
            obstacle->active = 0U;
            continue;
        }
        if (GameDraw_Overlap(DINO_X + 3U, (int16_t)(top + 2), 11U, DINO_HEIGHT - 2U,
                             obstacle->x, (int16_t)(GROUND_Y - obstacle->height),
                             obstacle->width, obstacle->height) != 0U) {
            self->gameOver = self->dirty = 1U;
            (void)OSI.buzzerPlay(BUZZER_TONE_C4, OS_USE_DEFAULT, 40U);
            return;
        }
    }

    // 3. 间距按像素而非固定时间计算，提速后仍保留一整次跳跃的空间。
    if (self->spawnGap <= speed) spawnObstacle(self, speed);
    else self->spawnGap = (uint16_t)(self->spawnGap - speed);
}

// ============================================================================
// 仙人掌绘制，负责按障碍尺寸绘制主干和两侧高低不同的枝杈。
// ============================================================================
static void drawCactus(uint8_t *pixels, const Obstacle *obstacle)
{
    int16_t top = (int16_t)(GROUND_Y - obstacle->height);
    int16_t stem = (int16_t)(obstacle->x + obstacle->width / 2 - 1);
    GameDraw_Fill(pixels, stem, top, 3, obstacle->height, 1U);
    GameDraw_Fill(pixels, obstacle->x, (int16_t)(top + obstacle->height / 3U),
                  2, (int16_t)(obstacle->height / 3U), 1U);
    GameDraw_Fill(pixels, obstacle->x, (int16_t)(top + obstacle->height * 2U / 3U),
                  (int16_t)(obstacle->width / 2U + 1U), 2, 1U);
    GameDraw_Fill(pixels, (int16_t)(obstacle->x + obstacle->width - 2), (int16_t)(top + 1),
                  2, (int16_t)(obstacle->height / 2U), 1U);
    GameDraw_Fill(pixels, stem, (int16_t)(top + obstacle->height / 2U),
                  (int16_t)(obstacle->width / 2U + 1U), 2, 1U);
}

// ============================================================================
// 游戏绘制，负责显示本局/最高分、地面及跑跳姿势，最后统一提交画面。
// ============================================================================
static OS_RESULT draw(DinoState *self)
{
    OS_RESULT result = OSI.clearBuffer();
    if (result != OS_ACCEPT) return result;
    uint8_t *pixels = OSI.getFrameBuffer();
    GameDraw_Fill(pixels, 0, 9, OS_DISPLAY_WIDTH, 1, 1U);
    GameDraw_Fill(pixels, 0, GROUND_Y, OS_DISPLAY_WIDTH, 1, 1U);
    for (uint8_t rock = 0U; rock < 8U; ++rock) {
        int16_t x = (int16_t)((rock * 19U + OS_DISPLAY_WIDTH - self->distance % OS_DISPLAY_WIDTH) %
                              OS_DISPLAY_WIDTH);
        GameDraw_Fill(pixels, x, (int16_t)(59U + (rock & 1U)), (int16_t)(2U + rock % 3U), 1, 1U);
    }
    for (uint8_t index = 0U; index < OBSTACLE_COUNT; ++index) {
        if (self->obstacles[index].active != 0U) drawCactus(pixels, &self->obstacles[index]);
    }
    int16_t top = (int16_t)(GROUND_Y - DINO_HEIGHT - self->heightQ8 / 256);
    const uint16_t *pose = self->heightQ8 != 0 || self->velocityQ8 != 0 ? DinoJumpRows :
                           ((self->worldSteps / 5U & 1U) != 0U ? DinoRunRows1 : DinoRunRows0);
    GameDraw_Sprite(pixels, DINO_X, top, pose, DINO_WIDTH, DINO_HEIGHT);
    uint32_t score = currentScore(self);
    // S 为本局分数，H 为最高分；末尾 ! 表示纪录读取或保存未成功。
    char hud[] = "S:00000 H:00000 ";
    GameDraw_Digits(&hud[2], score, 5U);
    GameDraw_Digits(&hud[10], GameScore_Best(&self->highScore, score), 5U);
    hud[15] = self->highScore.saveFailed != 0U ? '!' : ' ';
    result = OSI.setString(0U, hud, (uint8_t)(sizeof(hud) - 1U));
    if (result != OS_ACCEPT) return result;
    if (self->gameOver != 0U) {
        result = GameDraw_Panel(pixels, "GAME OVER", "Press: retry");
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
// 按下回调，负责在消抖确认按下后直接起跳，不等待单击或双击窗口。
// ============================================================================
// 一次按下只跳一次，空中按下不叠加跳跃；结束后按下会重开并立即开始第一次跳跃。
static void onPressed(void)
{
    DinoState *self = App_GetMemory();
    if (self->gameOver != 0U) {
        // 重开前仅重试尚未成功保存的纪录；resetGame 不会清除最高分状态。
        (void)GameScore_FinishRound(&self->highScore, DINO_SCORE_MAGIC, currentScore(self));
        resetGame(self);
    }
    if (self->heightQ8 != 0 || self->velocityQ8 != 0) return;
    self->velocityQ8 = JUMP_VELOCITY_Q8;
    self->dirty = 1U;
    (void)OSI.buzzerPlay(BUZZER_TONE_D5, OS_USE_DEFAULT, 4U);
}

// ============================================================================
// 长按回调，负责提交返回 Root 的切换请求。
// ============================================================================
static void onLongPress(void)
{
    (void)OSI.requestSwitch(0U);
}

// ============================================================================
// 游戏初始化，负责准备地面状态及首帧，进入后自动开始向前跑。
// ============================================================================
static OS_RESULT init(void)
{
    DinoState *self = App_GetMemory();
    GameScore_Load(&self->highScore, DINO_SCORE_MAGIC);
    resetGame(self);
    return draw(self);
}

// ============================================================================
// 游戏主循环服务，负责有界补步和约 25 帧绘图，碰撞后保留结束画面等待输入。
// ============================================================================
static void service(uint32_t elapsedTicks)
{
    DinoState *self = App_GetMemory();
    uint8_t wasGameOver = self->gameOver;
    if (self->gameOver == 0U) {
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
    // 仅处理首次碰撞结束的边沿，结束画面空转不会反复提交 Flash。
    if (wasGameOver == 0U && self->gameOver != 0U)
        (void)GameScore_FinishRound(&self->highScore, DINO_SCORE_MAGIC, currentScore(self));
    if (self->dirty != 0U) (void)draw(self);
}

// ============================================================================
// 正常退出，负责将主动结束的一局结算，保存失败时保留当前游戏供再次尝试。
// ============================================================================
static OS_RESULT exitApp(void)
{
    DinoState *self = App_GetMemory();
    OS_RESULT result = GameScore_FinishRound(&self->highScore, DINO_SCORE_MAGIC, currentScore(self));
    self->dirty = 1U;
    return result;
}

static const AppImage Image = {.ramSize = sizeof(DinoState)};

const AppDescriptor g_DinoApp = {
    .name = "Dino Run",
    .Logo = &DinoLogo,
    .image = &Image,
    .ops = {.init = init, .service = service, .exit = exitApp},
    .input = {
        .onPressed = onPressed,
        .onLongPress = onLongPress,
    },
};

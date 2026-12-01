/* 双缓冲 OLED：绘图、交换、提交 DMA 在主循环；中断只公布传输结果。 */
#include "oled.h"
#include "oledConst.h"
#include <stddef.h>
#include <string.h>

typedef uint32_t oledWord __attribute__((may_alias));
_Static_assert(sizeof(oledInitBitstream) == OLED_COMMAND_BUFFER_SIZE,
               "OLED command buffer must match the initialization stream");
_Static_assert(_Alignof(oledBuffer) >= 4U, "OLED buffer must be word aligned");
_Static_assert(offsetof(oledBuffer, oledData) % 4U == 0U, "OLED pixels must be word aligned");
_Static_assert(offsetof(oledBuffer, oledData) == offsetof(oledBuffer, commandByte) + 1U,
               "OLED control byte and pixels must be contiguous for DMA");
_Static_assert(OLED_WIDTH % sizeof(oledWord) == 0U, "OLED page must contain whole words");

enum {
    OLED_OFF,
    OLED_INIT_SEND,
    OLED_INIT_WAIT,
    OLED_IDLE,
    OLED_WINDOW_SEND,
    OLED_WINDOW_WAIT,
    OLED_PIXELS_SEND,
    OLED_PIXELS_WAIT,
    OLED_INIT_ERROR,
};

/* 此硬件通道仅绑定一个活动实例；命令流由该实例静态持有。 */
static OLED *ActiveOLED;
void oled_setContrast(OLED *const self, uint8_t value)
{
    self->contrast = value;
}

static const uint8_t WindowStream[] = {0x00U, 0x81U, 0xcfU, 0x21U, 0U, 127U, 0x22U, 0U, 7U};

/* DMA/I2C IRQ 中只改状态；下一段命令和缓冲交换都留给 Service。 */
static void oled_TransmitDone(OLED *self, OLED_STATUS result)
{
    self->status = (uint8_t)result;
}

/* STOP 尚未结束时底层返回 BUSY，下一次 Service 再提交。 */
static OLED_STATUS oled_Start_DMA(OLED *self, uint8_t *data, uint16_t len)
{
    self->status = OLED_BUSY;
    OLED_STATUS result = self->transmit(self, data, len);
    if (result != OLED_OK) self->status = (uint8_t)result;
    return result;
}

/* 上一帧 DMA 已停止；交换后按 32 位字复制新前台，供后续局部绘图。 */
static void oled_Exchange(OLED *self)
{
    oledBuffer *oldFront = self->frontBuffer;
    self->frontBuffer = self->backBuffer;
    self->backBuffer = oldFront;

    oledWord *dst = (oledWord *)self->backBuffer->oledData;
    const oledWord *src = (const oledWord *)self->frontBuffer->oledData;
    oledWord *const end = dst + OLED_BUFFER_SIZE / sizeof(oledWord);
    while (dst != end) {
        *dst++ = *src++; /* 对齐的 32 位读写，编译为 lw / sw。 */
    }
    self->exchangeBuffer = 0U;
}

// ============================================================================
// OLED 初始化，负责一次性检查引用、绑定回调并准备静态初始化命令。
// ============================================================================
// 不在本函数等待硬件；调用者必须持续执行 OLED_Service 才会启动实际传输。
OLED_STATUS oled_Init(OLED *self)
{
    if (self == NULL || self->address > 0x7FU || self->frontBuffer == NULL ||
        self->backBuffer == NULL || self->frontBuffer == self->backBuffer ||
        self->transmit == NULL) {
        return OLED_INVALID_ARGUMENT;
    }
    if (ActiveOLED != NULL && ActiveOLED != self) return OLED_BUSY;

    ActiveOLED = self;
    self->transmitCallBack = oled_TransmitDone;
    memcpy(self->commandStream, oledInitBitstream, sizeof(oledInitBitstream));
    self->frontBuffer->commandByte = 0x40U;
    self->backBuffer->commandByte = 0x40U;
    self->status = OLED_OK;
    self->exchangeBuffer = 1U; /* 初始化后至少显示一次当前后台画面。 */
    self->phase = OLED_INIT_SEND;
    return OLED_OK;
}

OLED_STATUS oled_setString(OLED *self, uint8_t page, const char *str, uint8_t charNum)
{
    uint8_t *pixels = &self->backBuffer->oledData[page * OLED_WIDTH];
    uint16_t column = 0U;
    for (uint8_t i = 0U; i < charNum && column + OLED_FONT_WIDTH <= OLED_WIDTH; ++i) {
        uint8_t ch = (uint8_t)str[i];
        if (ch == 0U) break;
        if (ch < ' ' || (uint16_t)(ch - ' ') >= sizeof(asc2_8x6) / sizeof(asc2_8x6[0])) {
            ch = '?';
        }
        memcpy(&pixels[column], asc2_8x6[ch - ' '], OLED_FONT_WIDTH);
        column += OLED_FONT_WIDTH;
    }
    return OLED_OK;
}

OLED_STATUS oled_clearBuffer(OLED *self)
{
    oledWord *pixels = (oledWord *)self->backBuffer->oledData;
    for (uint16_t i = 0U; i < OLED_BUFFER_SIZE / sizeof(oledWord); ++i) pixels[i] = 0U;
    return OLED_OK;
}

OLED_STATUS oled_setPages(OLED *self, uint8_t firstPage, const uint8_t *data, uint8_t pageCount)
{
    if (pageCount != 0U) {
        uint8_t *target = &self->backBuffer->oledData[firstPage * OLED_WIDTH];
        uint16_t length = (uint16_t)(pageCount * OLED_WIDTH);
        if (((uintptr_t)data & 3U) == 0U) {
            oledWord *dst = (oledWord *)target;
            const oledWord *src = (const oledWord *)data;
            for (uint16_t i = 0U; i < length / sizeof(oledWord); ++i) dst[i] = src[i];
        } else {
            memcpy(target, data, length);
        }
    }
    return OLED_OK;
}

OLED_STATUS oled_setBlockWords(OLED *const self, uint8_t x, uint8_t firstPage,
                               const uint32_t *data, uint8_t widthWords, uint8_t pageCount)
{
    for (uint8_t page = 0U; page < pageCount; ++page) {
        oledWord *dst = (oledWord *)&self->backBuffer->oledData[
            (firstPage + page) * OLED_WIDTH + x];
        for (uint8_t word = 0U; word < widthWords; ++word) *dst++ = *data++;
    }
    return OLED_OK;
}

OLED_STATUS oled_Flush(OLED *self)
{
    if (self == NULL || self != ActiveOLED || self->phase == OLED_OFF) {
        return OLED_INVALID_ARGUMENT;
    }
    if (self->phase == OLED_INIT_ERROR) return (OLED_STATUS)self->status;
    self->exchangeBuffer = 1U;
    if (self->phase == OLED_IDLE) self->status = OLED_OK; /* 允许重试上次帧错误。 */
    return OLED_OK;
}

// ============================================================================
// OLED 周期服务，负责推进初始化、双缓冲交换以及窗口和像素的异步发送。
// ============================================================================
// 1. 检查活动实例；2. 根据阶段提交 DMA 或等待结果；3. 归还缓冲后才交换或复用。
void OLED_Service(OLED *self)
{
    // 1. 仅活动实例能够推进硬件发送状态。
    if (self == NULL || self != ActiveOLED) return;

    // 2. 每次只推进一个发送阶段，BUSY 时留给下一次主循环重试。
    OLED_STATUS result;
    switch (self->phase) {
        case OLED_INIT_SEND:
            result = oled_Start_DMA(self, self->commandStream, sizeof(oledInitBitstream));
            if (result == OLED_OK) self->phase = OLED_INIT_WAIT;
            else if (result != OLED_BUSY) self->phase = OLED_INIT_ERROR;
            break;
        case OLED_INIT_WAIT:
            if (self->status == OLED_BUSY) break;
            if (self->status == OLED_OK) {
                // 初始化 DMA 已归还命令缓冲，之后仅复用为窗口命令。
                memcpy(self->commandStream, WindowStream, sizeof(WindowStream));
                self->phase = OLED_IDLE;
            } else self->phase = OLED_INIT_ERROR;
            break;
        case OLED_IDLE:
            if (self->status != OLED_OK ||
                (self->exchangeBuffer == 0U && self->autoFlush == 0U)) break;
            // 3. 到达空闲阶段时 DMA 已归还前台显存，才能交换并复制画面。
            if (self->exchangeBuffer != 0U) oled_Exchange(self);
            self->phase = OLED_WINDOW_SEND;
            break;
        case OLED_WINDOW_SEND:
            self->commandStream[2] = self->contrast; /* 上一段命令 DMA 已释放。 */
            result = oled_Start_DMA(self, self->commandStream, sizeof(WindowStream));
            if (result == OLED_OK) self->phase = OLED_WINDOW_WAIT;
            else if (result != OLED_BUSY) self->phase = OLED_IDLE;
            break;
        case OLED_WINDOW_WAIT:
            if (self->status == OLED_BUSY) break;
            self->phase = self->status == OLED_OK ? OLED_PIXELS_SEND : OLED_IDLE;
            break;
        case OLED_PIXELS_SEND:
            result = oled_Start_DMA(self, &self->frontBuffer->commandByte,
                                    OLED_BUFFER_SIZE + 1U);
            if (result == OLED_OK) self->phase = OLED_PIXELS_WAIT;
            else if (result != OLED_BUSY) self->phase = OLED_IDLE;
            break;
        case OLED_PIXELS_WAIT:
            if (self->status != OLED_BUSY) self->phase = OLED_IDLE;
            break;
        default:
            break;
    }
}

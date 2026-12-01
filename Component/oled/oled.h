#ifndef CH32CLOCK_OLED_H
#define CH32CLOCK_OLED_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define OLED_WIDTH 128U
#define OLED_PAGES 8U
#define OLED_BUFFER_SIZE (OLED_WIDTH * OLED_PAGES)
#define OLED_FONT_WIDTH 6U
#define OLED_COMMAND_BUFFER_SIZE 29U

typedef uint8_t OLED_STATUS;
enum {
    OLED_OK = 0,
    OLED_NACK,
    OLED_TIMEOUT,
    OLED_BUS_ERROR,
    OLED_ARBITRATION_LOST,
    OLED_INVALID_ARGUMENT,
    OLED_BUSY,
    OLED_DMA_ERROR,
};

typedef struct oledBuffer {
    uint8_t padding[3]; // 仅用于使后续显存按 4 字节对齐。
    uint8_t commandByte; // DMA 流首字节，固定为像素数据控制字 0x40。
    uint8_t oledData[OLED_BUFFER_SIZE] __attribute__((aligned(4))); // 本缓冲持有的页格式显存。
} oledBuffer;

/* OLED 持有发送状态和命令缓冲，引用平台提供的两块静态显存及传输接口。 */
typedef struct OLED {
    const uint8_t address; // 7 位 I2C 地址，初始化后不再修改。
    volatile OLED_STATUS status; // 仅由提交函数和完成回调更新，发送期间为 OLED_BUSY。
    uint8_t autoFlush; // 自动刷新标志位，由使用者维护，成功后可继续发送整屏。
    uint8_t exchangeBuffer; // 后台画面待提交标志位，由绘图端置位、内部交换函数清零。
    uint8_t phase; // 发送状态机阶段，仅由初始化和周期服务维护。
    uint8_t contrast; // 下一帧采用的对比度，由 oled_setContrast 更新。
    oledBuffer *frontBuffer; // 引用前台显存；DMA 借用期间必须保持有效且不变。
    oledBuffer *backBuffer; // 引用后台显存；仅主循环更新，不得跨 Service 缓存此指针。
    uint8_t commandStream[OLED_COMMAND_BUFFER_SIZE]; // 本实例持有的初始化/窗口命令暂存区。
    OLED_STATUS (*transmit)(struct OLED *self, uint8_t *data, uint16_t length); // 引用平台发送接口，OLED_OK 仅表示 DMA 已启动。
    void (*transmitCallBack)(struct OLED *self, OLED_STATUS result); // 内部完成回调，平台必须在归还 DMA 缓冲后调用。
} OLED;

extern OLED g_OLED;

/* 一次性检查配置、绑定完成回调并安排初始化命令，此后必须反复调用 Service。 */
OLED_STATUS oled_Init(OLED *self);

/* 以下绘图接口仅在主循环调用，self 必须已初始化，页面和源数据由调用者保证有效。
 * 仅写 backBuffer，不启动 DMA；所有绘图完成后再调用 oled_Flush。 */
OLED_STATUS oled_setString(OLED *self, uint8_t page, const char *str, uint8_t charNum);
OLED_STATUS oled_clearBuffer(OLED *self);
/* firstPage + pageCount <= OLED_PAGES；非空页源至少含 pageCount * 128 字节且不重叠。 */
OLED_STATUS oled_setPages(OLED *self, uint8_t firstPage, const uint8_t *data, uint8_t pageCount);
/* x 和 data 必须 4 字节对齐，宽度和页数必须非零，目标块必须位于屏内。
 * data 按页紧密排列，每页 widthWords 个字，不与目标块重叠。 */
OLED_STATUS oled_setBlockWords(OLED *self, uint8_t x, uint8_t firstPage,
                               const uint32_t *data, uint8_t widthWords, uint8_t pageCount);

/* 提交后台画面；真正交换、复制和发送都由主循环周期服务负责。 */
OLED_STATUS oled_Flush(OLED *self);
/* 主循环周期调用，每次最多推进一个 DMA 阶段，不等待 I2C 总线。 */
void OLED_Service(OLED *self);
/* 更新下一次窗口命令采用的对比度，调用者负责提交画面。 */
void oled_setContrast(OLED *self, uint8_t value);

#ifdef __cplusplus
}
#endif

#endif

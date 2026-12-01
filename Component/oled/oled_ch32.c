#include "oled_ch32.h"
#include "BSP/I2C.h"

/* CH32V203 适配层：此工程只有一个 g_OLED，使用 I2C1 的 DMA 发送通道。 */
static oledBuffer OLEDFrames[2];

static OLED_STATUS oled_CH32Result(I2C_HW_RESULT result)
{
    switch (result) {
        case I2C_OK: return OLED_OK;
        case I2C_NACK: return OLED_NACK;
        case I2C_BUSY: return OLED_BUSY;
        case I2C_TIMEOUT: return OLED_TIMEOUT;
        case I2C_INVALID_ARGUMENT: return OLED_INVALID_ARGUMENT;
        case I2C_DMA_ERROR: return OLED_DMA_ERROR;
        default: return OLED_BUS_ERROR;
    }
}

/* BSP 在 DMA/I2C 完成或出错时进入这里，直接通知 g_OLED。 */
static void oled_CH32Done(I2C_HW_RESULT result)
{
    g_OLED.transmitCallBack(&g_OLED, oled_CH32Result(result));
}

/* data[0] 已包含 OLED 控制字；BSP 负责地址阶段和整包 DMA。 */
static OLED_STATUS oled_CH32Transmit(OLED *self, uint8_t *data, uint16_t length)
{
    return oled_CH32Result(BSP_I2C_DMA_Transmit(data, (uint8_t)(self->address << 1),
                                                length, oled_CH32Done));
}

OLED g_OLED = {
    .address = 0x3CU,
    .contrast = 0xcfU,
    .frontBuffer = &OLEDFrames[0],
    .backBuffer = &OLEDFrames[1],
    .transmit = oled_CH32Transmit,
};

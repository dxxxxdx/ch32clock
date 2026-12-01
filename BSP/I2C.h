#ifndef CH32CLOCK_I2C_H
#define CH32CLOCK_I2C_H

#include <stdint.h>

typedef uint8_t I2C_HW_RESULT;
enum {
    I2C_OK = 0,
    I2C_NACK,
    I2C_BUS_ERROR,
    I2C_BUSY,
    I2C_TIMEOUT,
    I2C_INVALID_ARGUMENT,
    I2C_DMA_ERROR,
};

void BSP_DMA_I2C_Init(void);

/* 仅在主循环调用；source、length 和 onComplete 必须有效，address8b 的 bit0 必须为 0。
 * source[0] 是地址后的首字节，控制字必须包含在流中；I2C_OK 仅表示已提交。
 * DMA 借用 source，完成回调前必须保持有效且不变；回调仅记录结果，不提交下一包。
 * 成功时必须等到 BTF 才归还数据；STOP 尚未完成时，新提交返回 I2C_BUSY。 */
I2C_HW_RESULT BSP_I2C_DMA_Transmit(const uint8_t *source, uint8_t address8b,
                                  uint16_t length, void (*onComplete)(I2C_HW_RESULT result));

/* 初始化阶段同步探测：START + 8 位写地址 + STOP，bit0 必须为 0，不发送数据。
 * 有限轮询等待，不触发 DMA 完成回调；DMA 或总线忙时返回 I2C_BUSY。 */
I2C_HW_RESULT BSP_I2C_IsReady(uint8_t address8b);

#endif

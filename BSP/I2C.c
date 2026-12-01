#include "I2C.h"
#include "ch32v20x.h"

#define I2C1_CLOCK_MHZ 36U
#define I2C_ERROR_FLAGS (I2C_STAR1_BERR | I2C_STAR1_ARLO | I2C_STAR1_AF | I2C_STAR1_OVR | I2C_STAR1_TIMEOUT)

/* 一包发送的硬件阶段；START/ADDR/BTF 由 I2C 事件中断推进，数据由 DMA 发送。 */
enum {
    TX_IDLE,
    TX_WAIT_SB,
    TX_WAIT_ADDR,
    TX_DMA,
    TX_WAIT_BTF,
};

/* I2C1 独占这一份静态事务状态，忙闲仅由 phase 表达。 */
typedef struct {
    volatile uint8_t phase; // 主循环提交、中断推进的发送阶段，TX_IDLE 表示 DMA 已归还源数据。
    uint8_t address; // 当前事务的 8 位写地址，提交后仅由事件中断读取。
    void (*onComplete)(I2C_HW_RESULT result); // 当前事务引用的完成回调，源数据归还后调用。
} I2CTransmitState;

static I2CTransmitState I2C1Transmit;

/* 初始化 I2C1 的 400 kHz 时序和 DMA1 Channel6 的固定配置。
 * 前置条件：BSP_GPIO_Init 已设置 APB1=36 MHz 并配置 PB6/PB7。
 * 这里只准备硬件；每包的地址、源指针和长度由发送函数设置。 */
void BSP_DMA_I2C_Init(void)
{
    RCC->APB1PCENR |= RCC_APB1Periph_I2C1; /* I2C1 时钟。 */
    RCC->AHBPCENR |= RCC_AHBPeriph_DMA1; /* DMA1 时钟。 */

    /* BSP_GPIO_Init 已将 PCLK1 设为 36 MHz；快速模式 400 kHz，duty=2。
     * CCR=36 MHz/(3*400 kHz)=30；RTR=11。 */
    I2C1->CTLR1 = 0x0000u;
    I2C1->CTLR2 = I2C1_CLOCK_MHZ;
    I2C1->CKCFGR = I2C_CKCFGR_FS | 30U;  /* FS=1，CCR=30。 */
    I2C1->RTR = 0x000Bu;
    I2C1->OADDR1 = 0x4000u;  /* 7 位地址模式要求 bit14=1。 */
    I2C1->CTLR1 = I2C_CTLR1_PE;   /* PE=1，启用 I2C1。 */

    /* I2C1_TX 固定映射到 DMA1 Channel6；内存地址和长度每包设置。 */
    DMA1_Channel6->CFGR = 0x0000u;
    DMA1->INTFCR = 0x00F00000u;
    DMA1_Channel6->PADDR = (uint32_t)(uintptr_t)&I2C1->DATAR;
    DMA1_Channel6->CNTR = 0u;
    DMA1_Channel6->CFGR = DMA_CFGR1_PL_1 | DMA_CFGR1_MINC | DMA_CFGR1_DIR |
                          DMA_CFGR1_TCIE | DMA_CFGR1_TEIE; /* 高优先级、内存递增、内存到外设、完成/错误中断。 */

    I2C1Transmit.phase = TX_IDLE;
    I2C1Transmit.onComplete = 0;
}

/* 统一收尾一包发送，并将最终结果交给上层回调。
 * 成功时由 BTF 事件调用，源缓冲已可复用；失败时立即停止 DMA。
 * 两种结果都在仍为主机时请求 STOP，然后通知上层。 */
static void i2c_Finish(I2C_HW_RESULT result)
{
    if (I2C1Transmit.phase == TX_IDLE) {
        I2C1->STAR1 = (uint16_t)~I2C_ERROR_FLAGS; /* 无活动事务时只清遗留错误标志。 */
        return;
    }

    I2C1->CTLR2 = I2C1_CLOCK_MHZ;      /* 关事件/错误中断及 DMA 请求，保留 FREQ=36。 */
    DMA1_Channel6->CFGR &= ~DMA_CFGR1_EN;
    DMA1->INTFCR = 0x00F00000u;
    I2C1->STAR1 = (uint16_t)~I2C_ERROR_FLAGS;      /* AF/BERR/ARLO/OVR/TIMEOUT 写 0 清除。 */

    /* 成功时 BTF 已确认末字节发完；错误时也要释放总线。
     * 仲裁丢失后不再是主机，不能强发 STOP。 */
    if ((I2C1->STAR2 & I2C_STAR2_MSL) != 0u) {
        I2C1->CTLR1 |= I2C_CTLR1_STOP;
    }
    I2C1Transmit.phase = TX_IDLE;

    /* DMA 已归还源数据，发布完成结果；回调不在中断中提交下一包。 */
    __asm__ volatile ("fence rw, rw" ::: "memory");
    I2C1Transmit.onComplete(result);
}

// ============================================================================
// I2C 异步提交，负责借用源数据并启动一包写传输，I2C_OK 仅表示已提交。
// ============================================================================
// 1. 检查硬件忙闲；2. 配置 DMA 并绑定本次回调；3. 请求 START，由中断推进后续阶段。
I2C_HW_RESULT BSP_I2C_DMA_Transmit(const uint8_t *source, uint8_t address8b,
                                  uint16_t length, void (*onComplete)(I2C_HW_RESULT result))
{
    // 1. 上一包 STOP 尚未使 BUSY 清零时，下一包必须稍后再提交。
    if (I2C1Transmit.phase != TX_IDLE || (I2C1->STAR2 & I2C_STAR2_BUSY) != 0u) {
        return I2C_BUSY;
    }

    // 2. DMA 地址、长度和回调均来自本次借用，ADDR 事件到来前不启动通道。
    DMA1_Channel6->CFGR &= ~DMA_CFGR1_EN;
    DMA1->INTFCR = 0x00F00000u;
    DMA1_Channel6->MADDR = (uint32_t)(uintptr_t)source;
    DMA1_Channel6->CNTR = length;

    I2C1Transmit.address = address8b;
    I2C1Transmit.onComplete = onComplete;
    I2C1Transmit.phase = TX_WAIT_SB;

    // 3. 清除遗留标志，再放行事件并请求 START。
    I2C1->STAR1 = (uint16_t)~I2C_ERROR_FLAGS;
    PFIC->IPRR[1] = 0x00018001u; /* 清 DMA1_CH6、I2C1_EV、I2C1_ER pending。 */
    __asm__ volatile ("fence rw, rw" ::: "memory");
    I2C1->CTLR2 = I2C1_CLOCK_MHZ | I2C_CTLR2_ITEVTEN | I2C_CTLR2_ITERREN;       /* FREQ=36，打开事件/错误中断。 */
    I2C1->CTLR1 |= I2C_CTLR1_START;      /* 请求 START，等待事件中断处理 SB。 */
    return I2C_OK;
}

enum { I2C_READY_POLL_LIMIT = 100000U };

/* 探测由轮询独占地址阶段；同时检查错误，避免把 NACK 等成超时。 */
static I2C_HW_RESULT i2c_WaitReady_Block(uint16_t flag)
{
    for (uint32_t remaining = I2C_READY_POLL_LIMIT; remaining != 0U; --remaining) {
        uint16_t status = I2C1->STAR1;
        if ((status & I2C_STAR1_TIMEOUT) != 0U) return I2C_TIMEOUT;
        if ((status & (I2C_STAR1_BERR | I2C_STAR1_ARLO | I2C_STAR1_OVR)) != 0U) return I2C_BUS_ERROR; /* BERR/ARLO/OVR。 */
        if ((status & I2C_STAR1_AF) != 0U) return I2C_NACK;
        if ((status & flag) != 0U) return I2C_OK;
    }
    return I2C_TIMEOUT;
}

// ============================================================================
// I2C 启动探测，负责同步发送地址并在返回前结束探测事务。
// ============================================================================
// 暂停传输中断，有限轮询 START/ADDR 和错误，最后清标志并恢复原控制配置。
I2C_HW_RESULT BSP_I2C_IsReady(uint8_t address8b)
{
    if (I2C1Transmit.phase != TX_IDLE || (I2C1->STAR2 & I2C_STAR2_BUSY) != 0U) return I2C_BUSY;
    if ((I2C1->CTLR1 & I2C_CTLR1_PE) == 0U) return I2C_BUS_ERROR;

    uint16_t control2 = I2C1->CTLR2;
    /* 暂停 I2C 事件/错误/缓冲中断和 DMA 请求，ADDR 由本函数清除。 */
    I2C1->CTLR2 = control2 & (uint16_t)~0x1f00U;
    I2C1->STAR1 = (uint16_t)~I2C_ERROR_FLAGS;
    PFIC->IPRR[1] = 0x00018000U; /* 清 I2C1_EV/ER 遗留 pending。 */

    I2C1->CTLR1 |= I2C_CTLR1_START;
    I2C_HW_RESULT result = i2c_WaitReady_Block(I2C_STAR1_SB); /* SB。 */
    if (result == I2C_OK) {
        I2C1->DATAR = address8b; /* 读 STAR1 后写地址，清 SB。 */
        result = i2c_WaitReady_Block(I2C_STAR1_ADDR); /* ADDR 表示从设备已 ACK。 */
    }

    /* 顺序读 STAR1/STAR2，清除成功时的 ADDR；仍为主机才请求 STOP。
     * 仲裁丢失时不向其他主机的事务强发 STOP。 */
    (void)I2C1->STAR1;
    uint16_t status2 = I2C1->STAR2;
    I2C1->CTLR1 &= (uint16_t)~I2C_CTLR1_START; /* 也取消尚未完成的 START。 */
    if ((status2 & I2C_STAR2_MSL) != 0U) I2C1->CTLR1 |= I2C_CTLR1_STOP;
    I2C1->STAR1 = (uint16_t)~I2C_ERROR_FLAGS; /* 包括 NACK 的 AF 标志，均在返回前清除。 */

    if ((status2 & I2C_STAR2_MSL) != 0U) {
        uint32_t remaining = I2C_READY_POLL_LIMIT;
        while ((I2C1->CTLR1 & I2C_CTLR1_STOP) != 0U || (I2C1->STAR2 & I2C_STAR2_BUSY) != 0U) {
            if (--remaining == 0U) {
                result = I2C_TIMEOUT;
                break;
            }
        }
    }
    PFIC->IPRR[1] = 0x00018000U;
    I2C1->CTLR2 = control2;
    return result;
}

// ============================================================================
// I2C 事件中断，负责按发送阶段推进地址、DMA 启动和总线完成确认。
// ============================================================================
// 先处理错误；SB 写地址，ADDR 启动 DMA，BTF 归还源数据并通知上层。
void I2C1_EV_IRQHandler(void)
    __attribute__((interrupt("WCH-Interrupt-fast")));

void I2C1_EV_IRQHandler(void)
{
    uint16_t sr = I2C1->STAR1;
    if ((sr & I2C_ERROR_FLAGS) != 0u) {
        i2c_Finish((sr & I2C_STAR1_AF) != 0u ? I2C_NACK : I2C_BUS_ERROR);
        return;
    }

    if (I2C1Transmit.phase == TX_WAIT_SB && (sr & I2C_STAR1_SB) != 0u) {
        I2C1Transmit.phase = TX_WAIT_ADDR;
        I2C1->DATAR = I2C1Transmit.address; /* 读 STAR1 再写地址，清 SB。 */
    } else if (I2C1Transmit.phase == TX_WAIT_ADDR && (sr & I2C_STAR1_ADDR) != 0u) {
        (void)I2C1->STAR2;      /* 读 STAR1 再读 STAR2，清 ADDR。 */
        I2C1Transmit.phase = TX_DMA;
        DMA1_Channel6->CFGR |= DMA_CFGR1_EN;
        I2C1->CTLR2 = I2C1_CLOCK_MHZ | I2C_CTLR2_DMAEN | I2C_CTLR2_ITERREN; /* 开 DMA/错误中断；数据期关事件中断。 */
    } else if (I2C1Transmit.phase == TX_WAIT_BTF && (sr & I2C_STAR1_BTF) != 0u) {
        i2c_Finish(I2C_OK);
    }
}

// ============================================================================
// I2C DMA 中断，负责处理搬运错误或转入末字节发送完成等待。
// ============================================================================
// DMA 完成仅表示数据进入 DATAR，必须继续等待 BTF，不能提前归还源数据。
void DMA1_Channel6_IRQHandler(void)
    __attribute__((interrupt("WCH-Interrupt-fast")));

void DMA1_Channel6_IRQHandler(void)
{
    uint32_t flags = DMA1->INTFR & 0x00A00000u; /* TCIF6：完成；TEIF6：错误。 */
    DMA1->INTFCR = 0x00F00000u;
    if (I2C1Transmit.phase != TX_DMA) return;

    if ((flags & 0x00800000u) != 0u) {
        i2c_Finish(I2C_DMA_ERROR);
    } else if ((flags & 0x00200000u) != 0u) {
        DMA1_Channel6->CFGR &= ~DMA_CFGR1_EN;
        I2C1Transmit.phase = TX_WAIT_BTF;
        /* DMA 完成只说明最后一字节进入 DATAR；重新打开事件中断等 BTF。 */
        I2C1->CTLR2 = I2C1_CLOCK_MHZ | I2C_CTLR2_ITEVTEN | I2C_CTLR2_ITERREN;

        /* 若 BTF 恰好已到，直接收尾，避免漏掉完成事件。 */
        uint16_t sr = I2C1->STAR1;
        if ((sr & I2C_ERROR_FLAGS) != 0u) {
            i2c_Finish((sr & I2C_STAR1_AF) != 0u ? I2C_NACK : I2C_BUS_ERROR);
        } else if ((sr & I2C_STAR1_BTF) != 0u) {
            i2c_Finish(I2C_OK);
        }
    }
}

// ============================================================================
// I2C 错误中断，负责将 NACK 或总线错误交给统一收尾函数。
// ============================================================================
void I2C1_ER_IRQHandler(void)
    __attribute__((interrupt("WCH-Interrupt-fast")));

void I2C1_ER_IRQHandler(void)
{
    /* 地址或数据阶段 NACK 都从这里通知上层；无需在发送函数里轮询。 */
    uint16_t sr = I2C1->STAR1;
    if ((sr & I2C_ERROR_FLAGS) != 0u) {
        i2c_Finish((sr & I2C_STAR1_AF) != 0u ? I2C_NACK : I2C_BUS_ERROR);
    }
}

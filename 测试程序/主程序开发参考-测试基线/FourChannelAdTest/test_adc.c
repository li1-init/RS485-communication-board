/**
 * @file test_adc.c
 * @brief 采集 STC12C5A60S2 的 ADC4～ADC7，映射到实板 ADC1～ADC4。
 */
#include <intrins.h>

#include "STC12C5A60S2.H"
#include "test_adc.h"
#include "test_board.h"

#define ADC_FIRST_CHANNEL 4U       /* 实板 ADC1 从硬件通道 4 开始连续排列。 */
#define ADC_ALIGN_RIGHT 0x04U      /* AUXR1.ADRJ，清零后高 8 位在 ADC_RES。 */
#define ADC_CTRL_POWER 0x80U       /* 上电，速度位保持 00，选择最慢的转换档。 */
#define ADC_CTRL_START 0x08U       /* 写 1 发起转换。 */
#define ADC_CTRL_DONE 0x10U        /* 硬件置 1 表示转换完成。 */
#define ADC_RESULT_LOW_MASK 0x03U  /* 左对齐时 ADC_RESL 的低两位是结果的最低两位。 */
#define ADC_POWER_SETTLE_US 2000UL /* ADC 使能后预留 2 ms 上电稳定时间。 */
#define ADC_TIMEOUT_TICKS 20U      /* 约 5.2 ms 的单次转换等待上限。 */
#define ADC_POLL_LIMIT 4096U       /* 时基失效时仍保证转换等待能退出。 */

sbit AD_RS485_DIR = P1^0;           /* MAX485 方向脚，低电平禁用总线发送。 */

/**
 * @brief 把模拟输入设为高阻，启动 ADC 后等待稳定再允许采样。
 * @param pin_config 指向调用者提供的 P1ASF 快照存储位置。
 * @return ADC_INIT_OK 表示可以尝试转换；其他状态表示上电等待失败或参数无效。
 */
AdcInitStatus Adc_Init(uint8_t *pin_config)
{
    if (pin_config == 0)               /* 没有存储位置时禁止写入空指针。 */
    {
        return ADC_INIT_INVALID_ARGUMENT; /* 无法返回诊断快照，不启动 ADC。 */
    }
    AD_RS485_DIR = false;              /* 不占用 RS485 总线，本测试只经 USB 串口发送。 */
    P1M0 &= (uint8_t)~ADC_TEST_PIN_MASK; /* 清除模拟位的 M0，保留串口和 RS485 方向脚模式。 */
    P1M1 |= ADC_TEST_PIN_MASK;          /* 将四个 ADC 引脚配置为高阻输入。 */
    P1ASF = ADC_TEST_PIN_MASK;          /* 与板级配置一致，直接设置 P1.4～P1.7 的模拟功能位。 */
    AUXR1 &= (uint8_t)~ADC_ALIGN_RIGHT; /* 选择与结果拼接一致的左对齐格式。 */
    *pin_config = P1ASF;               /* 仅保存回读快照；是否能采样由转换和实测结果验证。 */
    ADC_CONTR = ADC_CTRL_POWER;         /* 上电且暂不发起转换。 */
    if (!Board_DelayUs(ADC_POWER_SETTLE_US)) /* 稳定时间由独立硬件计数保证。 */
    {
        ADC_CONTR = 0U;                 /* 计时失败时关闭 ADC，避免报告未稳定的读数。 */
        return ADC_INIT_SETTLE_ERROR;   /* 上报 PCA 稳定等待失败，不进入采样。 */
    }
    return ADC_INIT_OK;                 /* ADC 可接收转换请求。 */
}

/**
 * @brief 启动一次 ADC 转换并在有限时间内取回结果。
 * @param channel 已校验的硬件 ADC 通道号 4～7。
 * @return 成功返回原始 10 位值，等待超时返回 ADC_TEST_INVALID_SAMPLE。
 */
static uint16_t convert(uint8_t channel)
{
    const uint8_t setup = ADC_CTRL_POWER | channel; /* 保存当前通道、供电状态及慢速档。 */
    const uint16_t started_at = Board_Now();        /* 启动转换前的 Timer0 节拍。 */
    uint16_t guard;                                /* 转换标志轮询次数，限制异常等待。 */
    uint16_t result;                               /* 保存拼接后的 10 位转换结果。 */

    ADC_CONTR = setup | ADC_CTRL_START;          /* 清除旧完成标志，选择通道并启动本次转换。 */
    _nop_();                                    /* 启动写入后留出寄存器生效的第一拍。 */
    _nop_();                                    /* 继续等待，不提前读取完成标志。 */
    _nop_();                                    /* 补足启动后规定的指令间隔。 */
    _nop_();                                    /* 第四个空操作后才开始轮询。 */
    for (guard = 0U; guard < ADC_POLL_LIMIT; ++guard) /* 等待完成标志或任一超时条件。 */
    {
        if ((ADC_CONTR & ADC_CTRL_DONE) != 0U)   /* 只采用本次转换已完成的数据。 */
        {
            result = ((uint16_t)ADC_RES << 2U) | (ADC_RESL & ADC_RESULT_LOW_MASK); /* 拼接高 8 位和低 2 位。 */
            ADC_CONTR = setup;                   /* 清除本次标志并保持 ADC 上电。 */
            return result;                       /* 真实样本可能是 0，不能把它当作超时。 */
        }
        if ((uint16_t)(Board_Now() - started_at) >= ADC_TIMEOUT_TICKS) /* 无符号差值可跨时基回绕。 */
        {
            break;                               /* 结束本次转换等待，避免拖住其他通道。 */
        }
    }
    ADC_CONTR = setup;                            /* 清除启动与完成位，为下一路转换恢复一致状态。 */
    return ADC_TEST_INVALID_SAMPLE;               /* 上层将失败样本显示为 TIMEOUT。 */
}

/**
 * @brief 把实板端子索引映射成 ADC 硬件通道，舍弃首样本后取有效值。
 * @param index 实板端子索引 0～3。
 * @return 有效的 10 位采样值，或表示失败的 ADC_TEST_INVALID_SAMPLE。
 */
uint16_t Adc_Read(uint8_t index)
{
    uint8_t channel;                             /* 保存端子映射后的硬件通道号。 */

    if (index >= ADC_TEST_CHANNEL_COUNT)         /* 排除不属于这四个模拟端子的索引。 */
    {
        return ADC_TEST_INVALID_SAMPLE;           /* 不触发未知通道转换。 */
    }
    channel = ADC_FIRST_CHANNEL + index;          /* ADC1～4 依次映射到硬件通道 4～7。 */
    if (convert(channel) == ADC_TEST_INVALID_SAMPLE) /* 首次转换用于减小通道切换残留的影响。 */
    {
        return ADC_TEST_INVALID_SAMPLE;           /* 首次转换超时，直接交由上层报告。 */
    }
    return convert(channel);                      /* 采用同一通道的第二次转换结果。 */
}

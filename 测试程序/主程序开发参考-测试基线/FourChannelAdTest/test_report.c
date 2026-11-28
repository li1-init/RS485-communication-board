/**
 * @file test_report.c
 * @brief 将 ADC 测试结果组织为带分隔线、固定列宽的终端文本。
 */
#include "test_adc.h"
#include "test_board.h"
#include "test_report.h"

#define ADC_CAL_RAW 511U       /* ADC1 单点校准时的 10 位原始码。 */
#define ADC_CAL_CENTIVOLT 247U /* 同时在 ADC1 端子测到 2.47 V，单位为 0.01 V。 */
#define CENTIVOLT_PER_VOLT 100U /* 每伏包含 100 个 0.01 V，分隔整数和小数。 */

/* 由板卡网表确认，按 ADC1～ADC4 顺序保存串口行首；空格用于对齐。 */
static const char code channel_labels[ADC_TEST_CHANNEL_COUNT][14U] =
{
    "ADC1 (U43) : ",
    "ADC2 (U9)  : ",
    "ADC3 (U10) : ",
    "ADC4 (U35) : "
};

/**
 * @brief 发送程序存储器中的固定文本，遇单字节超时则截断。
 * @param text 指向零结尾的程序存储器字符串。
 * @return true 表示完整发出，false 表示串口超时。
 */
static bool send_text(const char code *text)
{
    while (*text != '\0')                     /* 顺序发送直至终止符，不发送终止符本身。 */
    {
        if (!Board_SendChar(*text))           /* 任意字节失败即截断当前报告。 */
        {
            return false;                    /* 让上层在下一周期发送新数据。 */
        }
        ++text;                               /* 移到下一待发送字节。 */
    }
    return true;                              /* 已送出整段文本。 */
}

/**
 * @brief 用 ADC1 的单点校准比例估算端子电压，输出两位小数及 V。
 * @param sample 有效的 ADC 原始值，范围为 0～1023。
 * @return true 表示电压及单位完整发出，false 表示发送超时。
 */
static bool send_voltage(uint16_t sample)
{
    /* 乘法使用 32 位防止溢出；加半个除数后舍入，结果单位为 0.01 V。 */
    const uint16_t centivolts = (uint16_t)(((uint32_t)sample * ADC_CAL_CENTIVOLT + ADC_CAL_RAW / 2U) / ADC_CAL_RAW);
    const uint8_t fraction = (uint8_t)(centivolts % CENTIVOLT_PER_VOLT); /* 保存 00～99 的两位小数。 */

    /* 当前校准下最高为 4.94 V，整数部分只需一位；按顺序发送并在超时时截断。 */
    return Board_SendChar((uint8_t)('0' + centivolts / CENTIVOLT_PER_VOLT)) &&
           Board_SendChar('.') &&
           Board_SendChar((uint8_t)('0' + fraction / 10U)) &&
           Board_SendChar((uint8_t)('0' + fraction % 10U)) &&
           send_text(" V");
}

/**
 * @brief 将一个寄存器字节输出为两位十六进制数。
 * @param value 待打印的完整寄存器值。
 * @return true 表示两位都发出，false 表示串口超时。
 */
static bool send_hex_byte(uint8_t value)
{
    static const char code digits[] = "0123456789ABCDEF"; /* 半字节到 ASCII 的查表数据。 */

    if (!Board_SendChar(digits[value >> 4U])) /* 右移取高四位，优先发送高位字符。 */
    {
        return false; /* 高位发送失败，不继续发送低位。 */
    }
    return Board_SendChar(digits[value & 0x0FU]); /* 屏蔽高四位，返回低位字符的发送结果。 */
}

/**
 * @brief 分组打印配置快照和四路采样，逐路区分实际零值和超时。
 * @param samples 按 ADC1～ADC4 顺序存放原始码或失败标记的数组。
 * @param count 样本数组可读元素数，应不少于 ADC_TEST_CHANNEL_COUNT。
 * @param pin_config 初始化时 P1ASF 的回读快照，仅用于对照写入值。
 * @return true 表示完整发送，false 表示数组无效或 UART 超时。
 */
bool Report_AdSamples(const uint16_t *samples, uint8_t count, uint8_t pin_config)
{
    uint8_t index;                              /* 依次打印四个通道，避免数组越界。 */

    if ((samples == 0) || (count < ADC_TEST_CHANNEL_COUNT)) /* 先验证指针和容量，再读取样本。 */
    {
        return false;                          /* 参数不完整，不访问数组。 */
    }
    if (!send_text("\r\n/**************** ADC ****************/\r\n")) /* 标记新一轮采样。 */
    {
        return false;                          /* 分隔线超时，结束本组。 */
    }
    /* 对照配置写入值和回读快照；仅在串口发送失败时截断报告。 */
    if (!send_text("ADC P1ASF: WRITE=0x") || !send_hex_byte(ADC_TEST_PIN_MASK) ||
        !send_text(" READ=0x") || !send_hex_byte(pin_config) || !send_text("\r\n"))
    {
        return false;                          /* 配置诊断行未发送完整，下一周期重新报告。 */
    }
    for (index = 0U; index < ADC_TEST_CHANNEL_COUNT; ++index) /* 每路占用一行，编号从 ADC1 起。 */
    {
        if (!send_text(channel_labels[index])) /* 输出端子对应的通道号与实板位号。 */
        {
            return false;                      /* 行首不完整，停止发送本组。 */
        }
        if (samples[index] == ADC_TEST_INVALID_SAMPLE) /* 本路转换失败时不输出数码。 */
        {
            if (!send_text("TIMEOUT"))         /* 用文本区分超时和合法的 0.00 V。 */
            {
                return false;                  /* 提示发送失败，结束本组。 */
            }
        }
        else if (!send_voltage(samples[index])) /* 有效样本转换成带单位的端子电压。 */
        {
            return false;                      /* 电压发送失败，结束本组。 */
        }
        if (!send_text("\r\n"))               /* 每个物理端子的读数独立换行。 */
        {
            return false;                      /* 换行未完成，不继续写入下一路。 */
        }
    }
    return true;                               /* 四路文本全部发送成功。 */
}

/**
 * @brief 输出阻止 ADC 启动采样的初始化失败原因。
 * @param status 首次初始化失败的阶段码。
 * @return true 表示诊断发出，false 表示状态不适用或 UART 超时。
 */
bool Report_AdInitError(AdcInitStatus status)
{
    if (status == ADC_INIT_OK) /* 初始化成功时不应打印失败提示。 */
    {
        return false; /* 忽略不适用的状态。 */
    }
    if (!send_text("\r\n/**************** ADC ****************/\r\n")) /* 另起一组诊断日志。 */
    {
        return false; /* 串口超时，本组不再继续发送。 */
    }
    if (status == ADC_INIT_SETTLE_ERROR) /* 已下发配置，但 ADC 上电稳定等待没有完成。 */
    {
        return send_text("ADC INIT ERROR: PCA SETTLE 2ms FAILED\r\n"); /* 明确区分 PCA 等待失败与 ADC 转换超时。 */
    }
    return send_text("ADC INIT ERROR: INVALID ARGUMENT OR STATUS\r\n"); /* 保留软件接口异常的独立提示。 */
}

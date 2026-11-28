/**
 * @file test_report.c
 * @brief 生成两种光耦测试工程使用的串口文本。
 */
#include "test_board.h"
#include "test_report.h"

/**
 * @brief 逐字符输出程序存储器中的固定文本。
 * @param text 指向以零结尾的编译期字符串。
 * @return true 表示完整发送，false 表示遇到发送超时。
 */
bool Report_Text(const char code *text)
{
    while (*text)                            /* 按顺序发送，遇到字符串结束符时退出。 */
    {
        if (!Board_SendChar(*text))          /* 字符超时时停止当前行，避免持续阻塞。 */
        {
            return false;                    /* 调用者可停止发送当前一组报告。 */
        }
        ++text;                              /* 移到下一字符。 */
    }
    return true;                             /* 已到达结尾且没有字符超时。 */
}

/**
 * @brief 输出 1～12 的十进制编号。
 * @param channel 输入或输出端子的编号。
 * @return true 表示编号已发出，false 表示未完成。
 */
bool Report_Channel(uint8_t channel)
{
    if (channel >= 10U)                      /* 两位编号先输出十位。 */
    {
        if (!Board_SendChar('1'))            /* 十位发送异常时停止，避免留下错误编号。 */
        {
            return false;                    /* 编号发送失败。 */
        }
        channel -= 10U;                      /* 取剩余个位。 */
    }
    return Board_SendChar('0' + channel);    /* 发送个位并返回底层发送结果。 */
}

#if TEST_RELAY_ENABLED
/**
 * @brief 输出单个电平的 ASCII 表示。
 * @param high true 为高电平，false 为低电平。
 * @return true 表示已发出，false 表示串口超时。
 */
static bool send_level(bool high)
{
    return Board_SendChar(high ? '1' : '0'); /* 保持原报告的高 1、低 0 格式。 */
}

/**
 * @brief 打印完整的输入快照，随后附上三路原始 GPIO 电平。
 * @param stable 位 0～11 对应稳定电平。
 * @param raw 位 0、4、5 对应 IN1、IN5、IN6 原始电平。
 */
void Report_Input(uint16_t stable, uint16_t raw)
{
    uint8_t channel;                         /* 按端子顺序遍历 IN1～IN12。 */

    if (!Report_Text("\r\n/**************************************/\r\n")) /* 分隔线发送失败时放弃本组。 */
    {
        return;                              /* 下一次触发时从新的报告边界开始。 */
    }
    for (channel = 1U; channel <= BOARD_INPUT_COUNT; ++channel) /* 所有输入各占一行。 */
    {
        if (!Report_Text("input") || !Report_Channel(channel) ||
            !Report_Text(channel < 10U ? "  : " : " : ") ||
            !send_level((stable & 1U) != 0U) || !Report_Text("\r\n")) /* 任一字段超时即停止。 */
        {
            return;                          /* 当前报告不完整，等待下次触发。 */
        }
        stable >>= 1;                        /* 将下一端子的电平移入最低位。 */
    }
    if (Report_Text("raw P4.1=") && send_level((raw & 0x01U) != 0U) &&
        Report_Text("  P2.1=") && send_level((raw & 0x10U) != 0U) &&
        Report_Text("  P2.0=") && send_level((raw & 0x20U) != 0U)) /* 诊断字段不经过消抖。 */
    {
        (void)Report_Text("\r\n");            /* 补上诊断行换行，超时则等下次触发再发新报告。 */
    }
}
#endif

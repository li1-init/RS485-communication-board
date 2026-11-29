/** @file serial.c
 * @brief 配置板载 CH340K 所接 UART1，并报告已确认的按钮触发。
 */
#include "serial.h"
#include "STC12C5A60S2.H"

#define UART_TIMER1_MODE 0x20U /* Timer1 模式2：8位自动重装作为 UART1 波特率源。 */
#define UART_TIMER1_MASK 0xF0U /* TMOD 高半字节属于 Timer1。 */
#define UART_TIMER1_RELOAD 0xFDU /* 11.0592 MHz、12T、SMOD=0 时约为 9600 bit/s。 */
#define UART_FRAME_MODE 0x50U /* UART1 模式1、8位数据、可接收、无校验。 */
#define UART_PIN_MASK 0x03U /* P3.0/RXD 与 P3.1/TXD 释放给串口硬件。 */
#define UART_SEND_POLL_LIMIT 4096U /* TI 未置位时的有限轮询上限，避免串口卡死。 */
#define UART_BUTTON_COUNT 4U /* 本工程只报告四个硬件按钮。 */
#define UART_MESSAGE_SIZE 29U /* 固定 ASCII 英文行，包含 CRLF，终端不需中文编码转换。 */

static const uint8_t code g_button_messages[UART_BUTTON_COUNT][UART_MESSAGE_SIZE] =
{
    {'B', 'u', 't', 't', 'o', 'n', ' ', '1', ' ', 't', 'r', 'i', 'g', 'g', 'e', 'r', 'e', 'd', ' ', '(', 'I', 'n', 'p', 'u', 't', '4', ')', 0x0DU, 0x0AU}, /* 报告按钮1及零起始输入号。 */
    {'B', 'u', 't', 't', 'o', 'n', ' ', '2', ' ', 't', 'r', 'i', 'g', 'g', 'e', 'r', 'e', 'd', ' ', '(', 'I', 'n', 'p', 'u', 't', '5', ')', 0x0DU, 0x0AU}, /* 报告按钮2及零起始输入号。 */
    {'B', 'u', 't', 't', 'o', 'n', ' ', '3', ' ', 't', 'r', 'i', 'g', 'g', 'e', 'r', 'e', 'd', ' ', '(', 'I', 'n', 'p', 'u', 't', '6', ')', 0x0DU, 0x0AU}, /* 报告按钮3及零起始输入号。 */
    {'B', 'u', 't', 't', 'o', 'n', ' ', '4', ' ', 't', 'r', 'i', 'g', 'g', 'e', 'r', 'e', 'd', ' ', '(', 'I', 'n', 'p', 'u', 't', '7', ')', 0x0DU, 0x0AU}  /* 报告按钮4及零起始输入号。 */
};

/** @brief 配置 UART1 为板载 USB 串口使用的 9600、8N1 格式。 */
void Serial_Init(void)
{
    TR1 = false; /* 重配 Timer1 前先停止，避免产生错误波特率。 */
    AUXR &= 0x3EU; /* 选择 Timer1 的 12T 时钟，兼容板载 11.0592 MHz 配置。 */
    TMOD = (TMOD & (uint8_t)~UART_TIMER1_MASK) | UART_TIMER1_MODE; /* 保留 Timer0 低半字节配置。 */
    TH1 = UART_TIMER1_RELOAD; /* 设置后续 UART 波特率周期的自动重装值。 */
    TL1 = UART_TIMER1_RELOAD; /* 令首次波特率计数与后续周期一致。 */
    SCON = UART_FRAME_MODE; /* 启用 UART1 模式1并允许接收，应用只使用发送。 */
    P3 |= UART_PIN_MASK; /* 释放 P3.0/P3.1 锁存，交由 UART1 输入和发送功能使用。 */
    TI = false; /* 清除旧发送完成标志，首字节必须等待自己的完成事件。 */
    TR1 = true; /* 启动 UART1 波特率时钟。 */
}

/** @brief 发送一行 ASCII 按钮触发文本，等待每个字节完成后再继续。
 * @param button 编号 1～4；数组按按钮编号从1开始排列。
 * @return true 表示 29 个字节全部发送，false 表示编号无效或轮询超时。
 */
bool Serial_SendButtonTrigger(uint8_t button)
{
    uint8_t index; /* 遍历当前按钮消息中的二十九个字节。 */
    uint16_t guard; /* 为每字节发送设置有限轮询次数。 */
    uint8_t code_index; /* 将按钮编号转换为从零开始的消息索引。 */

    if ((button < 1U) || (button > UART_BUTTON_COUNT)) /* 越界时不读取消息表。 */
    {
        return false; /* 调用者可区分无效编号。 */
    }
    code_index = (uint8_t)(button - 1U); /* 数组从0开始而按钮编号从1开始。 */
    for (index = 0U; index < UART_MESSAGE_SIZE; ++index) /* 按 ASCII 字节顺序发送整行。 */
    {
        TI = false; /* 清除前一字节的完成标志，避免将旧状态误认为发送成功。 */
        SBUF = g_button_messages[code_index][index]; /* 将当前消息字节交给 UART1。 */
        for (guard = 0U; guard < UART_SEND_POLL_LIMIT; ++guard) /* 最多轮询 4096 次等待 UART 完成。 */
        {
            if (TI) /* 硬件置位 TI 表示当前字符已移入串口发送完成。 */
            {
                break; /* 完成本字节后继续消息中的下一个字节。 */
            }
        }
        if (!TI) /* 轮询耗尽仍无完成标志，终止本行而不永久阻塞主循环。 */
        {
            return false; /* 本行可能不完整，交由后续触发重试报告。 */
        }
    }
    TI = false; /* 清除末字节完成标志，令下一次报告从干净状态开始。 */
    return true; /* CRLF 已发送，串口助手可显示完整一行。 */
}

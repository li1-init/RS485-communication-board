/** @file serial.c
 * @brief 配置 UART1 并提供 Modbus RTU 使用的逐字节收发。
 */
#include "serial.h"
#include "STC12C5A60S2.H"

#define UART_TIMER1_MODE 0x20U /* Timer1 模式2：8位自动重装作为 UART1 波特率源。 */
#define UART_TIMER1_MASK 0xF0U /* TMOD 高半字节属于 Timer1。 */
#define UART_TIMER1_RELOAD 0xFDU /* 11.0592 MHz、12T、SMOD=0 时约为 9600 bit/s。 */
#define UART_FRAME_MODE 0x50U /* UART1 模式1、8位数据、可接收、无校验。 */
#define UART_PIN_MASK 0x03U /* P3.0/RXD 与 P3.1/TXD 释放给串口硬件。 */
#define UART_SEND_POLL_LIMIT 4096U /* TI 未置位时的有限轮询上限，避免串口卡死。 */

/** @brief 配置 UART1 为 9600 bit/s、8N1，并启用接收。
 */
void Serial_Init(void)
{
    TR1 = false; /* 重配 Timer1 前先停止，避免产生错误波特率。 */
    AUXR &= 0x3EU; /* 选择 Timer1 的 12T 时钟。 */
    TMOD = (TMOD & (uint8_t)~UART_TIMER1_MASK) | UART_TIMER1_MODE; /* 保留 Timer0 配置。 */
    TH1 = UART_TIMER1_RELOAD; /* 设置后续波特率周期的自动重装值。 */
    TL1 = UART_TIMER1_RELOAD; /* 令首次波特率计数与后续周期一致。 */
    SCON = UART_FRAME_MODE; /* 启用 UART1 模式1并允许接收。 */
    P3 |= UART_PIN_MASK; /* 释放 P3.0/P3.1 锁存给 UART1。 */
    TI = false; /* 清除旧发送完成标志。 */
    RI = false; /* 清除可能遗留的接收标志。 */
    TR1 = true; /* 启动 UART1 波特率时钟。 */
}

/** @brief 非阻塞读取一个 UART1 接收字节。
 * @return true 表示本次取得一个字节。
 */
bool Serial_TryReadByte(uint8_t *value)
{
    if (!RI) /* 硬件未收到新字符时立即返回。 */
    {
        return false; /* 主循环继续处理按钮和定时阶段。 */
    }
    *value = SBUF; /* 读取 UART 数据寄存器。 */
    RI = false; /* 清除接收标志以等待下一字节。 */
    return true; /* 调用者累积并解析 RTU 帧。 */
}

/** @brief 通过 UART1 发送一帧，单字节超时后中止。
 * @return true 表示所有字节均完成发送。
 */
bool Serial_SendBytes(const uint8_t *bytes, uint8_t length)
{
    uint8_t index; /* 当前待发送字节索引。 */
    uint16_t guard; /* 每字节有限轮询，避免 TI 故障时永久卡住。 */

    for (index = 0U; index < length; ++index) /* 逐字节发送 Modbus RTU 帧。 */
    {
        TI = false; /* 只接受当前字节产生的发送完成标志。 */
        SBUF = bytes[index]; /* 装载 UART 发送寄存器。 */
        for (guard = 0U; guard < UART_SEND_POLL_LIMIT; ++guard) /* 等待当前字符发送完成。 */
        {
            if (TI) /* 硬件置位 TI 表示当前字符已发送。 */
            {
                break; /* 继续发送下一字节。 */
            }
        }
        if (!TI) /* 轮询耗尽表示串口未能完成传输。 */
        {
            return false; /* 不报告成功确认。 */
        }
    }
    TI = false; /* 清理末字节标志，下一帧从干净状态开始。 */
    return true; /* 完整响应帧已发送。 */
}

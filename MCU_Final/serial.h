/** @file serial.h
 * @brief 声明板载 USB 串口初始化和按钮触发文本报告接口。
 */
#ifndef FINAL_SERIAL_H
#define FINAL_SERIAL_H

#include "app_types.h"

/** @brief 配置 UART1 为 9600 bit/s、8N1，不启用接收中断。 */
void Serial_Init(void);

/** @brief 通过 UART1 输出本轮确认的按钮触发消息。
 * @param button 编号 1～4；其他数值不发送。
 * @return true 表示整行均已发送，false 表示 UART 发送超时或编号无效。
 */
bool Serial_SendButtonTrigger(uint8_t button);
#endif

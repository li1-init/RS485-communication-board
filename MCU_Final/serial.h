/** @file serial.h
 * @brief 声明 UART1 的 Modbus RTU 逐字节收发接口。
 */
#ifndef FINAL_SERIAL_H
#define FINAL_SERIAL_H

#include "app_types.h"

/** @brief 配置 UART1 为 9600 bit/s、8N1，不启用接收中断。 */
void Serial_Init(void);

/** @brief 非阻塞读取一个已接收字节。
 * @param value 接收字节的写入位置。
 * @return true 表示读到字节，false 表示当前无数据。
 */
bool Serial_TryReadByte(uint8_t *value);

/** @brief 阻塞发送指定长度的响应帧，等待每字节发送完成。
 * @param data 帧数据。
 * @param length 字节数。
 * @return true 表示帧已发送完成。
 */
bool Serial_SendBytes(const uint8_t *bytes, uint8_t length);
#endif

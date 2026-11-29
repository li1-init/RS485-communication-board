/** @file modbus.h
 * @brief 声明上位机 FC05 线圈写入服务。
 */
#ifndef FINAL_MODBUS_H
#define FINAL_MODBUS_H

/** @brief 轮询 UART1 并处理收到的 Modbus RTU 请求。
 */
void Modbus_Poll(void);

#endif

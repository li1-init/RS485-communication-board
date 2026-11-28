#ifndef SERIAL_H                        // 防止串口头文件被重复包含
#define SERIAL_H                        // 定义串口头文件保护宏

#define SERIAL_PORT_USB 0               // 使用 0 表示 USB 转串口 UART1
#define SERIAL_PORT_RS485 1             // 使用 1 表示 RS485 UART2
#define SERIAL_RX_CAPACITY 8            // 固定长度 Modbus 请求接收缓存容量
#define SERIAL_FRAME_GAP_MS 5           // 使用 5 ms 静默间隔判定 RTU 帧结束
#define SERIAL_TX_TIMEOUT_LOOPS 60000U  // 单字节发送等待上限，避免硬件异常时主循环永久阻塞

void serial_init(void);                 // 配置 UART1、UART2 及其波特率发生器
void serial_start(void);                // 在其他模块初始化完成后开放串口中断
unsigned char serial_take_frame(unsigned char port, unsigned char *frame,
                                unsigned char capacity); // 取出一帧已接收报文
void serial_send(unsigned char port, const unsigned char *bytes,
                 unsigned char count); // 通过指定串口发送一段字节数据

#endif                                  // 结束 SERIAL_H 头文件保护

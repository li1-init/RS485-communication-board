#include "serial.h"                     // 引入串口模块接口和端口编号
#include "board.h"                      // 引入 RS485 收发方向控制引脚
#include "timer.h"                      // 引入毫秒计时接口用于 RTU 帧间隔判断

static volatile unsigned char rx[2][SERIAL_RX_CAPACITY]; // 分别保存两个端口的接收字节
static volatile unsigned int last_rx[2]; // 记录两个端口各自最近一次接收时间
static volatile unsigned char rx_len[2]; // 记录两个端口当前接收帧长度
static volatile unsigned char rx_overflow[2]; // 标记接收缓存溢出的端口

static unsigned char uart_send_byte(unsigned char port, unsigned char value) // 等待并发送一个 UART 字节
{
    unsigned int timeout = SERIAL_TX_TIMEOUT_LOOPS; // 为单字节发送设置硬件异常保护
    if (port == SERIAL_PORT_USB) {      // 判断是否使用 USB 串口 UART1
        TI = 0;                         // 清除 UART1 发送完成标志
        SBUF = value;                   // 将字节写入 UART1 发送寄存器
        while (!TI && --timeout) { }    // 等待发送完成或达到超时上限
        if (!timeout) return 0;          // UART1 异常时返回失败，避免永久卡死
        TI = 0;                         // 清除发送完成标志供下一个字节使用
    } else {                            // RS485 端口使用 UART2
        S2CON &= ~0x02;                 // 清除 UART2 发送完成标志
        S2BUF = value;                  // 将字节写入 UART2 发送寄存器
        while (!(S2CON & 0x02) && --timeout) { } // 等待发送完成或达到超时上限
        if (!timeout) return 0;          // UART2 异常时返回失败，避免永久卡死
        S2CON &= ~0x02;                 // 清除发送完成标志供下一个字节使用
    }                                   // 结束端口选择
    return 1;                           // 返回本字节已成功发送
}

void serial_init(void)                  // 配置两个串口但暂不使能接收中断
{
    TH1 = 0xFD;                         // 设置 UART1 的 9600 bit/s 波特率重装值
    TL1 = 0xFD;                         // 初始化 Timer1 当前计数值
    BRT = 0xFD;                         // 设置 UART2 波特率定时器重装值
    SCON = 0x50;                        // 配置 UART1 为 8 位可变波特率并允许接收
    S2CON = 0x50;                       // 配置 UART2 为 8 位可变波特率并允许接收
    PCON &= ~0x80;                      // 关闭 SMOD 倍速以匹配默认波特率设置
    AUXR |= 0x10;                       // 启动 UART2 波特率发生器
    TR1 = 1;                            // 启动 UART1 使用的 Timer1
}

void serial_start(void)                 // 所有应用模块准备完成后开放串口中断
{
    ES = 1;                             // 允许 UART1 接收中断
    IE2 |= 0x01;                        // 允许 UART2 接收中断
    EA = 1;                             // 开放单片机总中断
}

unsigned char serial_take_frame(unsigned char port, unsigned char *frame,
                                unsigned char capacity) // 从串口缓存安全取出完整帧
{
    unsigned char count, i;             // 声明本帧长度和缓存复制计数器
    if (port > SERIAL_PORT_RS485) return 0; // 无效端口不读取任何缓存
    if (port == SERIAL_PORT_USB) ES = 0; // 暂停 UART1 接收中断以保护共享缓存
    else IE2 &= ~0x01;                  // 暂停 UART2 接收中断以保护共享缓存
    if (!rx_len[port] ||                // 没有已接收字节时尚无可取帧
        (unsigned int)(timer_now() - last_rx[port]) < SERIAL_FRAME_GAP_MS) { // 检查帧尾静默间隔
        if (port == SERIAL_PORT_USB) ES = 1; // 恢复 UART1 接收中断
        else IE2 |= 0x01;               // 恢复 UART2 接收中断
        return 0;                       // 当前没有完整帧可供处理
    }                                   // 结束无完整帧处理
    count = (rx_overflow[port] || rx_len[port] > capacity) // 溢出或目标缓冲过小时丢弃整帧
          ? 0 : rx_len[port];           // 否则取得缓存中的接收长度
    for (i = 0; i < count; ++i) frame[i] = rx[port][i]; // 将缓存内容复制到调用者缓冲
    rx_len[port] = 0;                   // 清空当前帧长度以接收下一帧
    rx_overflow[port] = 0;              // 清除溢出状态
    if (port == SERIAL_PORT_USB) ES = 1; // 恢复 UART1 接收中断
    else IE2 |= 0x01;                   // 恢复 UART2 接收中断
    return count;                       // 返回取出的报文长度，0 表示已丢弃或无帧
}

void serial_send(unsigned char port, const unsigned char *bytes,
                 unsigned char count) // 将字节数组发送到指定端口，异常时提前终止并恢复端口
{
    unsigned char i;                    // 声明发送循环计数器
    if (port > SERIAL_PORT_RS485) return; // 无效端口直接返回

    if (port == SERIAL_PORT_USB) ES = 0; // 发送期间暂停 UART1 接收中断
    else {                              // 开始通过 RS485 半双工链路发送
        IE2 &= ~0x01;                   // 发送期间暂停 UART2 接收中断
        RS485_DIR = 1;                  // 将 MAX485 切换到发送方向
    }                                   // 结束发送方向设置
    for (i = 0; i < count; ++i) {       // 按顺序发送全部字节
        if (!uart_send_byte(port, bytes[i])) { // 任一字节发送失败即停止当前报文
            break;                      // 避免在故障串口上继续阻塞
        }
    }
    if (port == SERIAL_PORT_USB) {      // 完成 USB 串口发送后的清理
        RI = 0;                         // 清除可能残留的 UART1 接收标志
        ES = 1;                         // 恢复 UART1 接收中断
    } else {                            // 完成 RS485 发送后的清理
        RS485_DIR = 0;                  // 将 MAX485 切回接收方向
        S2CON &= ~0x01;                 // 清除可能残留的 UART2 接收标志
        IE2 |= 0x01;                    // 恢复 UART2 接收中断
    }                                   // 结束发送后的端口恢复
}

void uart1_isr(void) interrupt 4       // UART1 中断服务程序，接收 USB 串口字节
{
    unsigned char value;                // 保存从 UART1 读取的接收字节
    if (RI) {                            // 确认本次中断由接收事件触发
        RI = 0;                         // 清除 UART1 接收中断标志
        value = SBUF;                   // 从 UART1 数据寄存器读取字节
        if ((unsigned int)(timer_now() - last_rx[SERIAL_PORT_USB]) >= // 检查是否开始新一帧
            SERIAL_FRAME_GAP_MS) {
            rx_len[SERIAL_PORT_USB] = 0; // 新帧开始时清空旧帧长度
            rx_overflow[SERIAL_PORT_USB] = 0; // 新帧开始时清除旧溢出标记
        }                               // 结束新帧识别
        last_rx[SERIAL_PORT_USB] = timer_now(); // 记录本次接收时刻
        if (rx_len[SERIAL_PORT_USB] < SERIAL_RX_CAPACITY) { // 检查缓存是否还有空间
            rx[SERIAL_PORT_USB][rx_len[SERIAL_PORT_USB]] = value; // 将字节追加到 USB 缓存
            ++rx_len[SERIAL_PORT_USB];   // 增加 USB 缓存长度
        } else rx_overflow[SERIAL_PORT_USB] = 1; // 缓存已满时标记整帧溢出
    }                                   // 结束 UART1 接收中断处理
}

void uart2_isr(void) interrupt 8       // UART2 中断服务程序，接收 RS485 字节
{
    unsigned char value;                // 保存从 UART2 读取的接收字节
    if (S2CON & 0x01) {                 // 确认 UART2 接收标志已置位
        S2CON &= ~0x01;                 // 清除 UART2 接收中断标志
        value = S2BUF;                  // 从 UART2 数据寄存器读取字节
        if ((unsigned int)(timer_now() - last_rx[SERIAL_PORT_RS485]) >= // 检查是否开始新一帧
            SERIAL_FRAME_GAP_MS) {
            rx_len[SERIAL_PORT_RS485] = 0; // 新帧开始时清空旧帧长度
            rx_overflow[SERIAL_PORT_RS485] = 0; // 新帧开始时清除旧溢出标记
        }                               // 结束新帧识别
        last_rx[SERIAL_PORT_RS485] = timer_now(); // 记录本次接收时刻
        if (rx_len[SERIAL_PORT_RS485] < SERIAL_RX_CAPACITY) { // 检查缓存是否还有空间
            rx[SERIAL_PORT_RS485][rx_len[SERIAL_PORT_RS485]] = value; // 将字节追加到 RS485 缓存
            ++rx_len[SERIAL_PORT_RS485]; // 增加 RS485 缓存长度
        } else rx_overflow[SERIAL_PORT_RS485] = 1; // 缓存已满时标记整帧溢出
    }                                   // 结束 UART2 接收中断处理
}

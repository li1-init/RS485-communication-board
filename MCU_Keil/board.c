#include "board.h"                      // 引入板级引脚和寄存器定义

void board_outputs(unsigned int bits)   // 将逻辑输出位图写到物理输出引脚
{
    /* 光耦 LED 低电平有效，当前 EDA 网表中的 OUT1..OUT8 与 P0.0..P0.7 顺序一致。 */
    unsigned char p0 = 0;               // 暂存 P0 输出值，默认各路输出关闭
    unsigned char p2 = P2 & 0xC3;       // 保留 P2.0、P2.1、P2.6、P2.7 输入锁存状态
    p2 &= 0xC3;                         // 先清除 OUT9..OUT12 的四个输出位
    if (!(bits & 0x001)) p0 |= 0x01;    // OUT1 关闭时将 P0.0 拉高
    if (!(bits & 0x002)) p0 |= 0x02;    // OUT2 关闭时将 P0.1 拉高
    if (!(bits & 0x004)) p0 |= 0x04;    // OUT3 关闭时将 P0.2 拉高
    if (!(bits & 0x008)) p0 |= 0x08;    // OUT4 关闭时将 P0.3 拉高
    if (!(bits & 0x010)) p0 |= 0x10;    // OUT5 关闭时将 P0.4 拉高
    if (!(bits & 0x020)) p0 |= 0x20;    // OUT6 关闭时将 P0.5 拉高
    if (!(bits & 0x040)) p0 |= 0x40;    // OUT7 关闭时将 P0.6 拉高
    if (!(bits & 0x080)) p0 |= 0x80;    // OUT8 关闭时将 P0.7 拉高
    if (!(bits & 0x100)) p2 |= 0x04;    // OUT9 关闭时将 P2.2 拉高
    if (!(bits & 0x200)) p2 |= 0x08;    // OUT10 关闭时将 P2.3 拉高
    if (!(bits & 0x400)) p2 |= 0x10;    // OUT11 关闭时将 P2.4 拉高
    if (!(bits & 0x800)) p2 |= 0x20;    // OUT12 关闭时将 P2.5 拉高
    P0 = p0;                            // 一次性更新 P0 的八路输出
    P2 = p2;                            // 更新 P2 输出同时保留输入引脚锁存值
}

unsigned int board_inputs(void)         // 读取 12 路物理隔离输入并编码为位图
{
    /* MCU 侧有上拉，输入脚为低电平时表示外部输入有效。 */
    unsigned int bits = 0;              // 清空输入状态位图
    if (!IN1) bits |= 0x001;             // 将 IN1 状态放入位 0
    if (!IN2) bits |= 0x002;             // 将 IN2 状态放入位 1
    if (!IN3) bits |= 0x004;             // 将 IN3 状态放入位 2
    if (!IN4) bits |= 0x008;             // 将 IN4 状态放入位 3
    if (!IN5) bits |= 0x010;             // 将 IN5 状态放入位 4
    if (!IN6) bits |= 0x020;             // 将 IN6 状态放入位 5
    if (!IN7) bits |= 0x040;             // 将 IN7 状态放入位 6
    if (!IN8) bits |= 0x080;             // 将 IN8 状态放入位 7
    if (!IN9) bits |= 0x100;             // 将 IN9 状态放入位 8
    if (!IN10) bits |= 0x200;            // 将 IN10 状态放入位 9
    if (!IN11) bits |= 0x400;            // 将 IN11 状态放入位 10
    if (!IN12) bits |= 0x800;            // 将 IN12 状态放入位 11
    return bits;                         // 返回 12 路输入位图
}

unsigned int board_adc(unsigned char channel) // 启动一次 ADC 转换并返回 10 位结果
{
    unsigned int timeout = 60000U;       // 设置 ADC 转换等待上限，避免异常时永久卡住
    /* 原理图 ADC1..4 对应单片机硬件 ADC 通道 4..7。 */
    ADC_CONTR = 0x80 | (channel + 4);   // 打开 ADC 并选择对应硬件通道
    _nop_(); _nop_(); _nop_(); _nop_(); // 等待模拟输入多路器切换稳定
    ADC_CONTR |= 0x08;                  // 启动本次 ADC 转换
    while (!(ADC_CONTR & 0x10) && --timeout) { } // 等待转换完成或超时
    if (!timeout) return 0xFFFF;        // 超时返回无效样本标记
    ADC_CONTR &= ~0x10;                 // 清除 ADC 转换完成标志
    return ((unsigned int)ADC_RES << 2) | (ADC_RESL & 3); // 合并高 8 位和低 2 位结果
}

void board_init(void)                   // 配置板级 IO 默认状态和 ADC 硬件
{
    P0 = 0xFF;                          // 将 P0 置高，确保低电平有效输出初始关闭
    P2 = 0xFF;                          // 将 P2 置高，预置输出关闭并释放输入引脚
    P3 = 0xFF;                          // 将 P3 置高，预置输入和串口引脚状态
    P4 = 0xFF;                          // 将 P4 置高，预置隔离输入引脚状态
    P1 = 0xFF;                          // 将 P1 置高，预置 RS485 和 ADC 引脚状态
    RS485_DIR = 0;                      // MAX485 的 DE 与 /RE 相连，默认切到接收
    AUXR1 &= ~0x14;                     // 选择 UART2 的 P1.2/P1.3 引脚并设置 ADC 对齐方式
    P1ASF = 0xF0;                       // 将 P1.4..P1.7 配置为 ADC 模拟输入
    ADC_CONTR = 0x80;                   // 使能 ADC 模块
    board_outputs(0);                   // 再次明确关闭全部 12 路物理输出
}

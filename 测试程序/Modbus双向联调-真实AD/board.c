#include "board.h"                      // 引入板级引脚和寄存器定义
#include "timer.h"                      // ADC 转换使用统一的毫秒时基限制等待。

/**
 * @brief 联调版禁止驱动物理负载，任何请求均保持所有输出关闭。
 */
void board_outputs_off(void)
{
    P0 = 0xFFU;                        // P0 全高，关闭 OUT1～OUT8。
    P2 |= 0x3CU;                       // 只置高 OUT9～OUT12 的锁存位，不复制输入脚读值。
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

/**
 * @brief 使用实板验证过的转换顺序采样一次。
 * @param channel 外部 ADC1～ADC4 的零基索引。
 * @return 10 位原始码，索引非法或转换超时则返回 0xFFFF。
 */
unsigned int board_adc(unsigned char channel)
{
    unsigned char setup;              // 保留 ADC 电源、采样速度及硬件通道配置。
    unsigned int guard = 4096U;         // 即使毫秒时基停止也限制轮询次数。
    unsigned int start_ms = timer_now(); // 记录本次转换开始时间，用于毫秒级超时。
    unsigned int result;               // 保存左对齐的 10 位原始码。

    if (channel >= 4U) {               // 不对未知模拟脚启动转换。
        return 0xFFFFU;                // 保留原有无效值约定。
    }
    setup = 0x80U | (channel + 4U);     // 电源开启、慢速档、硬件通道 ADC4～ADC7。
    ADC_CONTR = setup | 0x08U;          // 清旧完成位后启动转换。
    _nop_();                           // 启动后等待第一拍。
    _nop_();                           // 等待启动位生效。
    _nop_();                           // 避免过早读完成位。
    _nop_();                           // 补足四个空操作后再读。
    while (!(ADC_CONTR & 0x10U)) {     // 硬件置位才表示转换完成。
        if ((--guard == 0U) || (unsigned int)(timer_now() - start_ms) >= 6U) {
            ADC_CONTR = setup;          // 异常时恢复到未启动状态，为下一次采样清标志。
            return 0xFFFFU;             // 上位机不得把超时当作零伏。
        }
    }
    result = ((unsigned int)ADC_RES << 2U) | (ADC_RESL & 3U); // 合并高八位和低两位。
    ADC_CONTR = setup;                 // 清完成位并保留 ADC 供电。
    return result;                     // 返回本次转换的合法原始码。
}

void board_init(void)                   // 配置板级 IO 默认状态和 ADC 硬件
{
    P0 = 0xFF;                          // 将 P0 置高，确保低电平有效输出初始关闭
    P2 = 0xFF;                          // 将 P2 置高，预置输出关闭并释放输入引脚
    P3 = 0xFF;                          // 将 P3 置高，预置输入和串口引脚状态
    P4 = 0xFF;                          // 将 P4 置高，预置隔离输入引脚状态
    P1 = 0xFF;                          // 将 P1 置高，预置 RS485 和 ADC 引脚状态
    P0M1 = 0x00U;                      // 按实板测试配置 P0 的八路为推挽。
    P0M0 = 0xFFU;                      // 推挽输出主动保持关断所需的高电平。
    P2M0 = 0x3CU;                      // 仅 P2.2～P2.5 为推挽输出。
    P2M1 = 0xC3U;                      // 其余四个 P2 输入脚采用高阻，保留外部上拉。
    RS485_DIR = 0;                      // MAX485 的 DE 与 /RE 相连，默认切到接收
    AUXR1 &= ~0x14;                     // 选择 UART2 的 P1.2/P1.3 引脚并设置 ADC 对齐方式
    P1M0 &= 0x0FU;                     // 保持串口与方向脚模式，清除四路模拟脚 M0。
    P1M1 |= 0xF0U;                     // 四路模拟输入使用高阻模式。
    P1ASF = 0xF0U;                     // 直接开启模拟功能，不以回读作为采样条件。
    ADC_CONTR = 0x80;                   // 使能 ADC 模块
    board_outputs_off();               // 再次明确关闭全部 12 路物理输出。
}

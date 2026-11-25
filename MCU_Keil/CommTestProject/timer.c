#include "timer.h"                      // 引入定时器模块对外接口
#include "STC12C5A60S2.H"               // 引入 STC12C5A60S2 定时器寄存器定义

static volatile unsigned int tick_ms;   // 由定时器中断递增的系统毫秒计数

void timer_init(void)                   // 初始化 Timer0 为 1 ms 周期中断
{
    AUXR &= ~0xC5;                      // 将 Timer0、Timer1 和波特率定时器设为 12T 时钟
    TMOD = 0x21;                        // Timer0 配置为 16 位定时，Timer1 配置为 8 位自动重载
    TH0 = 0xFC;                         // 写入 Timer0 1 ms 重装值的高字节
    TL0 = 0x66;                         // 写入 Timer0 1 ms 重装值的低字节
    ET0 = 1;                            // 允许 Timer0 中断
    TR0 = 1;                            // 启动 Timer0 计时
}

unsigned int timer_now(void)            // 安全读取 16 位系统毫秒计数
{
    unsigned int now;                   // 保存本次读取的时间值
    unsigned char was_enabled = ET0;    // 保存 Timer0 中断原有使能状态
    ET0 = 0;                            // 暂停 Timer0 中断，避免 16 位读取期间被更新
    now = tick_ms;                      // 读取完整的 16 位毫秒计数
    ET0 = was_enabled;                  // 恢复调用前的 Timer0 中断状态
    return now;                         // 返回稳定的时间快照
}

void timer0_isr(void) interrupt 1       // Timer0 中断服务程序，每毫秒执行一次
{
    TH0 = 0xFC;                         // 重装 Timer0 高字节以保持 1 ms 周期
    TL0 = 0x66;                         // 重装 Timer0 低字节以保持 1 ms 周期
    ++tick_ms;                          // 推进系统毫秒计数
}

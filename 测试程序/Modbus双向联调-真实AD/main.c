#include "adc.h"       // 引入 ADC 采集模块接口
#include "board.h"     // 引入板级 IO 初始化接口
#include "modbus.h"    // 引入 Modbus 协议处理接口
#include "serial.h"    // 引入双串口通信接口
#include "timer.h"     // 引入系统毫秒计时接口

void main(void)        // 单片机程序入口
{
    board_init();      // 初始化板上引脚并将所有物理输出置为关闭
    timer_init();      // 配置并启动 1 ms 系统定时基准
    serial_init();     // 配置 USB 串口和 RS485 串口，但暂不开放中断
    modbus_init();     // 初始化 Modbus 从站状态、地址和安全超时
    serial_start();    // 所有模块就绪后再开放串口和总中断
    adc_init();        // 时基已开始计数，在首次转换前等待 ADC 上电稳定。

    while (1) {                                    // 主循环持续轮询各模块任务
        adc_task();                                // 到达采样周期时更新四路 ADC 样本
        modbus_task();                             // 检查通信在线状态和输出失效保护
        modbus_poll(SERIAL_PORT_USB);              // 处理 USB 串口收到的 Modbus 请求
        modbus_poll(SERIAL_PORT_RS485);            // 处理 RS485 串口收到的 Modbus 请求
    }                                              // 主循环永不退出
}

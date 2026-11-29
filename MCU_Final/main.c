/** @file main.c
 * @brief 启动板级硬件并轮询硬件触发动作。
 */
#include "board.h"
#include "serial.h"
#include "sequence.h"

/** @brief 启动时先保证输出关断，自检成功后才执行输入与动作扫描。 */
void main(void)
{
    if (!Board_Init()) /* 硬件节拍自检失败时禁止开始机械动作。 */
    {
        /* 故障锁定，输出保持初始化时的全关；复位才能重新自检。 */
        for (;;)
        {
        }
    }
    Serial_Init(); /* 配置板载 CH340K 所接 UART1，按钮事件使用 9600、8N1 输出。 */
    Sequence_Init(); /* 初始化输入资格和动作状态，避免上电误触发。 */
    for (;;) /* 工作期间持续扫描，全部定时由硬件节拍推进。 */
    {
        uint8_t button = Sequence_Poll(); /* 获取本轮唯一接受的按钮触发；忙时按键返回零。 */
        if (button != 0U) /* 只报告新接受的触发，动作过程和释放状态不重复打印。 */
        {
            Serial_SendButtonTrigger(button); /* 在板载 USB 串口打印“按钮N触发”并换行。 */
        }
    }
}

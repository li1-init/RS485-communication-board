/**
 * @file opto_test_main.c
 * @brief 以流水灯方式循环点亮逻辑 OUT0～OUT11。
 */
#include "test_board.h"
#include "test_report.h"

#define OUTPUT_COUNT 12U                                 /* 逻辑输出 OUT0～OUT11。 */
#define STEP_TICKS (BOARD_TICKS_PER_SECOND / 2U)         /* 每路保持约 500 ms。 */

/**
 * @brief 逐路循环点亮输出，便于肉眼核对实际端子顺序。
 */
#pragma OPTIMIZE (5)
void main(void)
{
    uint8_t channel = 0U;                                /* 从逻辑 OUT0 开始。 */
    uint16_t started_at;                                 /* 当前输出点亮的起始节拍。 */

    if (!Board_Init())                                   /* 初始化异常时保持安全输出状态。 */
    {
        while (true)                                     /* 等待复位，不启动输出测试。 */
        {
        }
    }
    (void)Report_Text("Output chase test: OUT0-OUT11\r\n");

    while (true)                                         /* 流水灯持续运行，断电或复位后停止。 */
    {
        Board_SelectOutput(channel);                     /* 先全关，再只点亮当前逻辑输出。 */
        (void)(Report_Text("OUT") &&                     /* 串口同步报告当前通道。 */
               Report_Channel(channel) &&
               Report_Text(" ON\r\n"));
        started_at = Board_Now();                        /* 从切换完成后开始计算亮灯时间。 */
        while ((uint16_t)(Board_Now() - started_at) < STEP_TICKS) /* 等待约半秒后切换下一路。 */
        {
        }
        ++channel;                                       /* 递增逻辑输出编号。 */
        if (channel >= OUTPUT_COUNT)                     /* OUT11 后回到 OUT0。 */
        {
            channel = 0U;
        }
    }
}

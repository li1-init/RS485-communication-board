/**
 * @file ad_test_main.c
 * @brief 定时采集四路模拟端子，并通过板载 USB 串口输出原始值。
 */
#include "test_adc.h"
#include "test_board.h"
#include "test_report.h"

#define AD_REPORT_TICKS BOARD_TICKS_PER_SECOND /* 每秒采集并发送一组四路读数。 */

/**
 * @brief 关闭板上输出，然后循环采样并报告四路 ADC。
 */
void main(void)
{
    AdcInitStatus adc_status;                   /* 保存初始化成败及失败阶段，供后续串口报告。 */
    uint8_t pin_config = 0U;                    /* 保存上电配置后的 P1ASF 快照，初值表示尚未回读。 */
    uint8_t index;                              /* 遍历实板 ADC1～ADC4，索引范围为 0～3。 */
    uint16_t last_report;                       /* 上一组开始采样时的 Timer0 节拍。 */
    uint16_t now;                               /* 本轮轮询读取的 Timer0 节拍。 */
    uint16_t samples[ADC_TEST_CHANNEL_COUNT];   /* 暂存同一轮的四路 10 位原始结果或失败标记。 */

    if (!Board_Init())                         /* 时基或串口未能初始化时，不启动 ADC 流程。 */
    {
        while (true)                           /* 保持输出关闭，仅由复位结束此状态。 */
        {
        }
    }
    Board_SelectOutput(0U);                     /* 显式关闭全部低有效光耦输出。 */
    adc_status = Adc_Init(&pin_config);          /* 记录首次初始化结果及寄存器快照。 */
    last_report = (uint16_t)(Board_Now() - AD_REPORT_TICKS); /* 第一组无需等待一个周期。 */
    while (true)                               /* 轮询时基，不用整秒的阻塞延时。 */
    {
        now = Board_Now();                     /* 取得可跨回绕计算的当前节拍。 */
        if ((uint16_t)(now - last_report) < AD_REPORT_TICKS) /* 未到本轮的采样时间。 */
        {
            continue;                         /* 本轮无需占用 ADC 或串口。 */
        }
        last_report = now;                     /* 记录采样起点，串口发送不累加到采样周期。 */
        if (adc_status != ADC_INIT_OK)         /* ADC 未就绪时不采样，报告首次失败原因。 */
        {
            (void)Report_AdInitError(adc_status); /* 串口超时则等到下一周期再发。 */
            continue;                          /* 跳过四路采样，等待人工检查并复位。 */
        }
        for (index = 0U; index < ADC_TEST_CHANNEL_COUNT; ++index) /* 先依次采齐四路，再统一打印。 */
        {
            samples[index] = Adc_Read(index);   /* 即使单路超时，其余通道也继续采集。 */
        }
        (void)Report_AdSamples(samples, ADC_TEST_CHANNEL_COUNT, pin_config); /* 同组发送配置快照和四路读数。 */
    }
}

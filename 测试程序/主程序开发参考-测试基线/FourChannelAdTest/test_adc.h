/**
 * @file test_adc.h
 * @brief 提供四路模拟端子的采样接口。
 */
#ifndef TEST_ADC_H
#define TEST_ADC_H

#include "test_types.h"

#define ADC_TEST_CHANNEL_COUNT 4U       /* ADC1～ADC4 的实际端子数。 */
#define ADC_TEST_INVALID_SAMPLE 0xFFFFU /* 采样失败标记，区别于有效的 0～1023。 */
#define ADC_TEST_PIN_MASK 0xF0U         /* P1ASF 的位 4～7 对应四路 ADC 输入。 */

typedef enum
{
    ADC_INIT_OK,                  /* 已下发配置且上电等待完成，可以尝试转换。 */
    ADC_INIT_SETTLE_ERROR,        /* ADC 上电后的 PCA 稳定等待失败。 */
    ADC_INIT_INVALID_ARGUMENT     /* 调用者未提供寄存器快照存储位置。 */
} AdcInitStatus;

/**
 * @brief 配置四个模拟引脚并等待 ADC 上电稳定。
 * @param pin_config 指向 P1ASF 回读值的存储位置，回读值仅用于诊断。
 * @return ADC_INIT_OK 表示可以尝试转换；其他状态表示上电等待失败或参数无效。
 */
AdcInitStatus Adc_Init(uint8_t *pin_config);

/**
 * @brief 读取指定端子，丢弃切换通道后的第一次转换。
 * @param index 端子索引 0～3，依次对应 ADC1～ADC4。
 * @return 成功返回 0～1023，参数无效或转换超时返回 ADC_TEST_INVALID_SAMPLE。
 */
uint16_t Adc_Read(uint8_t index);

#endif

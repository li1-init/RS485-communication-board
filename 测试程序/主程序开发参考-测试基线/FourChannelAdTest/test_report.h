/**
 * @file test_report.h
 * @brief 格式化并发送四路 ADC 诊断文本。
 */
#ifndef TEST_REPORT_H
#define TEST_REPORT_H

#include "test_adc.h"

/**
 * @brief 逐行输出 ADC1～ADC4 的端子位号和估算电压，或转换失败提示。
 * @param samples 调用者提供的四路样本数组，按端子编号顺序排列。
 * @param count 数组中有效元素数，至少为四个。
 * @param pin_config 初始化时 P1ASF 的回读快照，仅用于对照写入值。
 * @return true 表示整组发送完毕，false 表示参数无效或串口超时。
 */
bool Report_AdSamples(const uint16_t *samples, uint8_t count, uint8_t pin_config);

/**
 * @brief 把 ADC 初始化失败状态发送到 USB 串口。
 * @param status 首次初始化的失败原因，不能是 ADC_INIT_OK。
 * @return true 表示提示已发出，false 表示状态无效或串口超时。
 */
bool Report_AdInitError(AdcInitStatus status);

#endif

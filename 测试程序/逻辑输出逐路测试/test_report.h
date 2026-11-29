/**
 * @file test_report.h
 * @brief 声明测试终端的 UART 文本报告接口。
 */
#ifndef TEST_REPORT_H
#define TEST_REPORT_H

#include "test_types.h"
#include "test_config.h"

/**
 * @brief 发送位于程序存储器中的零结尾字符串。
 * @param text 项目中的固定报告文本。
 * @return true 表示全部发送，false 表示某个字符超时。
 */
bool Report_Text(const char code *text);

/**
 * @brief 输出一个输入或输出端子的十进制编号。
 * @param channel 端子编号，有效范围为 1～12。
 * @return true 表示编号已发送，false 表示串口超时。
 */
bool Report_Channel(uint8_t channel);

#if TEST_RELAY_ENABLED
/**
 * @brief 逐行发送 12 路稳定输入和三路原始诊断值。
 * @param stable 端子顺序的稳定电平位图。
 * @param raw 最近一次采样得到的原始位图。
 */
void Report_Input(uint16_t stable, uint16_t raw);
#endif

#endif

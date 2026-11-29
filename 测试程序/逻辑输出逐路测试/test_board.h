/**
 * @file test_board.h
 * @brief 声明输入采样、板级时基、硬件延时和 UART 发送接口。
 */
#ifndef TEST_BOARD_H
#define TEST_BOARD_H

#include "test_types.h"
#include "test_config.h"

#define BOARD_INPUT_COUNT 12U              /* 实板 EXT_IN1～EXT_IN12 的通道数。 */
#define BOARD_INPUT_MASK 0x0FFFU           /* 位 0～11 分别表示各 MCU 输入脚的电平。 */
#define BOARD_TICKS_PER_SECOND 3840U       /* 11.0592 MHz ÷ 12 ÷ 240，单位为节拍每秒。 */
#define BOARD_DELAY_MAX_US 5000000UL      /* 单次阻塞延时上限 5 秒，确保微秒换算不溢出。 */

/**
 * @brief 关闭全部输出，配置输入、UART1 和定时器，并启动测试时基。
 * @return true 表示寄存器配置回读正确，false 表示配置异常且时基与 UART 未启动。
 */
bool Board_Init(void);

/**
 * @brief 使用独立 PCA 计数器阻塞延时，晶振标称频率为 11.0592 MHz。
 * @param duration_us 延时微秒数，0 立即成功，最大值为 BOARD_DELAY_MAX_US。
 * @return true 表示延时完成，false 表示参数越界、PCA 未启动或计数异常。
 * @note Board_Init 成功后从主循环调用。延时期间中断可运行，两次计数采样须相隔小于 71 ms。
 */
bool Board_DelayUs(uint32_t duration_us);

/**
 * @brief 原子读取由 Timer0 中断更新的节拍计数。
 * @return 自板级初始化以来的节拍计数，按 16 位自然回绕。
 */
uint16_t Board_Now(void);

#if TEST_RELAY_ENABLED
/**
 * @brief 按实物端子顺序采集全部输入引脚的原始电平。
 * @return 位 0～11 对应 IN1～IN12，置位为 MCU 高电平，清位为低电平。
 */
uint16_t Board_ReadInputs(void);
#endif

/**
 * @brief 通过 UART1 发送一个字符，并限制等待发送完成的时间和轮询次数。
 * @param character 待发送的 8 位字符。
 * @return true 表示硬件已置位发送标志，false 表示超时并已复位串口配置。
 */
bool Board_SendChar(uint8_t character);

#if !TEST_RELAY_ENABLED
/**
 * @brief 关断全部输出，再按逻辑编号打开指定的一路。
 * @param channel 0～11 表示逻辑 OUT0～OUT11，其他值表示保持全关。
 */
void Board_SelectOutput(uint8_t channel);
#endif

#endif

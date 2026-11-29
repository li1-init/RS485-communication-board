/** @file board.h
 * @brief 提供数字光耦和硬件节拍的板级接口。
 */
#ifndef FINAL_BOARD_H
#define FINAL_BOARD_H

#include "app_types.h"

#define BOARD_OUT(channel) ((uint16_t)(1U << (channel))) /* OUT0～OUT11 映射到位 0～11。 */
#define BOARD_INPUT_COUNT 4U /* 仅监视按钮1～按钮4对应的四路硬件输入。 */

/** @brief 关闭输出并启动硬件节拍。
 * @return true 表示定时器已通过溢出自检；false 表示输出保持关闭。
 */
bool Board_Init(void);

/** @brief 读取一致的硬件节拍快照。
 * @return 启动后累计的 1/3840 秒节拍，按 32 位自然回绕。
 */
uint32_t Board_Now(void);

/** @brief 读取逻辑 Input4～Input7 并反相为按钮有效位图。
 * @return 位 0～3 对应按钮1～按钮4；低有效输入表示 MCU 读到低电平。
 */
uint8_t Board_ReadActiveInputs(void);

/** @brief 按实物端子映射提交输出位图。
 * @param enabled 位 0～11 分别对应 OUT0～OUT11，置位开启；0 表示全关。
 */
void Board_WriteOutputs(uint16_t enabled);
#endif

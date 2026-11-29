/** @file sequence.h
 * @brief 声明硬件脉冲确认和非阻塞动作接口。
 */
#ifndef FINAL_SEQUENCE_H
#define FINAL_SEQUENCE_H

#include "app_types.h"

/** @brief 初始化输入确认状态，要求各路先稳定释放才能触发。 */
void Sequence_Init(void);

/** @brief 扫描输入并推进动作，返回本轮新触发的按钮编号。
 * @return 1～4 表示本轮确认按钮触发，0 表示没有可报告的新触发。
 */
uint8_t Sequence_Poll(void);
#endif

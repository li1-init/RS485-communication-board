/** @file app_types.h
 * @brief 为 Keil C51 提供定宽整数和布尔类型兼容层。
 */
#ifndef FINAL_APP_TYPES_H
#define FINAL_APP_TYPES_H

#ifdef __C51__
typedef unsigned char uint8_t;  /* C51 的 8 位端口和位图类型。 */
typedef unsigned int uint16_t;  /* C51 的 16 位输出掩码类型。 */
typedef unsigned long uint32_t; /* C51 的 32 位节拍类型。 */
typedef unsigned char bool;    /* C51 不提供 C99 标准布尔头，使用兼容类型。 */
#define true ((bool)1U)  /* 布尔真值。 */
#define false ((bool)0U) /* 布尔假值。 */
#else
#include <stdint.h>
#include <stdbool.h>
#endif
#endif

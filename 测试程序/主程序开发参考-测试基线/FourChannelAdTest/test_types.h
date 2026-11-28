/**
 * @file test_types.h
 * @brief 提供测试工程使用的定宽整数和布尔类型。
 */
#ifndef TEST_TYPES_H
#define TEST_TYPES_H

#ifdef __C51__
/* 此版 C51 的 char、int、long 分别为 8、16、32 位，且未提供 C99 类型头文件。 */
typedef unsigned char uint8_t;  /* 8 位无符号值，用于寄存器、索引和字节。 */
typedef unsigned int uint16_t;  /* 16 位无符号值，用于节拍快照和 ADC 原始值。 */
typedef unsigned long uint32_t; /* 32 位无符号值，用于微秒参数和计数换算。 */
typedef unsigned char bool;     /* C51 的布尔兼容类型，业务代码使用 true 和 false。 */
#define true ((bool)1U)         /* C51 兼容层的布尔真值。 */
#define false ((bool)0U)        /* C51 兼容层的布尔假值。 */
#else
#include <stdint.h>
#include <stdbool.h>
#endif

#endif

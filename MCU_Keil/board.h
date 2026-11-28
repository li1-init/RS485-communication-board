#ifndef BOARD_H                          // 防止板级头文件被重复包含
#define BOARD_H                          // 定义板级头文件保护宏
#include "STC12C5A60S2.H"                // 引入 STC12C5A60S2 官方寄存器定义

sbit RS485_DIR = P1^0;                  // RS485 收发方向控制，低电平接收
sbit IN1 = P4^1;                        // 隔离输入 IN1，低电平表示有效
sbit IN2 = P4^4;                        // 隔离输入 IN2，低电平表示有效
sbit IN3 = P2^7;                        // 隔离输入 IN3，低电平表示有效
sbit IN4 = P2^6;                        // 隔离输入 IN4，低电平表示有效
sbit IN5 = P2^1;                        // 隔离输入 IN5，低电平表示有效
sbit IN6 = P2^0;                        // 隔离输入 IN6，低电平表示有效
sbit IN7 = P4^0;                        // 隔离输入 IN7，低电平表示有效
sbit IN8 = P3^7;                        // 隔离输入 IN8，低电平表示有效
sbit IN9 = P3^2;                        // 隔离输入 IN9，低电平表示有效
sbit IN10 = P3^3;                       // 隔离输入 IN10，低电平表示有效
sbit IN11 = P3^4;                       // 隔离输入 IN11，低电平表示有效
sbit IN12 = P3^5;                       // 隔离输入 IN12，低电平表示有效

/* 输出位图 bit0..bit7 对应 OUT1..OUT8/P0.0..P0.7，bit8..bit11 对应 OUT9..OUT12/P2.2..P2.5。 */
void board_init(void);                  // 初始化板级 IO、串口复用和 ADC 硬件
unsigned int board_inputs(void);        // 读取并返回 12 路隔离输入状态位
void board_outputs(unsigned int bits);  // 按位设置板上 12 路物理输出状态
unsigned int board_adc(unsigned char channel); // 读取指定 ADC 硬件通道的转换结果
#endif                                  // 结束 BOARD_H 头文件保护

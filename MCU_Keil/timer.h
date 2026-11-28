#ifndef TIMER_H                         // 防止定时器头文件被重复包含
#define TIMER_H                         // 定义定时器头文件保护宏

void timer_init(void);                  // 配置并启动 1 ms 系统定时器
unsigned int timer_now(void);           // 原子读取当前系统毫秒计数

#endif                                  // 结束 TIMER_H 头文件保护

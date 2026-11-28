/*
 * RS485通讯板 - 光耦输出模块测试程序
 *
 * 功能：
 *   1. 循环测试 OUT1~OUT12 输出
 *   2. 每路输出保持 2 秒，方便测量电压
 *   3. 通过 UART1 发送详细测试状态
 *   4. 支持继电器负载测试
 *
 * 硬件连接：
 *   - USB Type-B (CH340K) 或 USB-TTL 连接 P3.0/P3.1
 *   - 串口参数: 9600, 8N1
 *   - OUT1~OUT12 连接继电器或负载
 *   - 用万用表测量光耦输出端电压
 *
 * 测试方法：
 *   1. 烧录此 HEX 文件到 STC12C5A60S2
 *   2. 打开串口终端 (9600, 8N1)
 *   3. 观察串口输出的测试信息
 *   4. 用万用表测量每路输出电压
 *   5. 确认继电器动作声音
 *
 * 晶振: 11.0592 MHz
 * MCU: STC12C5A60S2
 * 编译: Keil C51
 */

#include "STC12C5A60S2.H"

/* OUT 编号对应实板端子。U184 和 U188 的通道顺序在此补偿。 */
sbit OUT1  = P0^3;
sbit OUT2  = P0^2;
sbit OUT3  = P0^1;
sbit OUT4  = P0^0;
sbit OUT5  = P0^4;
sbit OUT6  = P0^5;
sbit OUT7  = P0^6;
sbit OUT8  = P0^7;
sbit OUT9  = P2^5;
sbit OUT10 = P2^4;
sbit OUT11 = P2^3;
sbit OUT12 = P2^2;

/* 定义12路输入引脚 (用于测试反馈) */
sbit IN1  = P4^1;
sbit IN2  = P4^4;
sbit IN3  = P2^7;
sbit IN4  = P2^6;
sbit IN5  = P2^1;
sbit IN6  = P2^0;
sbit IN7  = P4^0;
sbit IN8  = P3^7;
sbit IN9  = P3^2;
sbit IN10 = P3^3;
sbit IN11 = P3^4;
sbit IN12 = P3^5;

/* 测试参数配置 */
#define TEST_DURATION_MS  2000U    /* 每路输出保持时间 2秒 */
#define TEST_CYCLE_COUNT  3        /* 完整循环次数 */
#define CHANNEL_OFF_MS    2000U    /* 首路及每次切换前保持全关 2 秒 */

/* UART1 初始化 (9600, 8N1) */
static void uart1_init(void)
{
    TMOD = (TMOD & 0x0F) | 0x20;   /* Timer1 8位自动重载 */
    TH1 = 0xFD;                     /* 11.0592MHz, 9600 bps */
    TL1 = 0xFD;
    PCON &= ~0x80;                  /* SMOD=0 */
    SCON = 0x50;                    /* 模式1, 8位UART, 允许接收 */
    TR1 = 1;                        /* 启动 Timer1 */
    TI = 0;
    RI = 0;
}

/* 发送单个字符 */
static void uart_putc(unsigned char ch)
{
    SBUF = ch;
    while (!TI) { }
    TI = 0;
}

/* 发送字符串 */
static void uart_puts(char code *str)
{
    while (*str) {
        uart_putc(*str);
        str++;
    }
}

/* 发送十六进制字节 */
static void uart_hex8(unsigned char value)
{
    unsigned char nibble;
    nibble = (value >> 4) & 0x0F;
    uart_putc(nibble < 10 ? '0' + nibble : 'A' + nibble - 10);
    nibble = value & 0x0F;
    uart_putc(nibble < 10 ? '0' + nibble : 'A' + nibble - 10);
}

/* 发送十六进制字 */
static void uart_hex16(unsigned int value)
{
    uart_hex8((unsigned char)(value >> 8));
    uart_hex8((unsigned char)value);
}

/* 发送十进制数字 */
static void uart_dec(unsigned int value)
{
    unsigned char buf[6];
    unsigned char i = 0;

    if (value == 0) {
        uart_putc('0');
        return;
    }

    while (value > 0) {
        buf[i++] = '0' + (value % 10);
        value /= 10;
    }

    while (i > 0) {
        uart_putc(buf[--i]);
    }
}

/* 1ms 延时 (基于 Timer0) */
static void delay_1ms(void)
{
    /* 11.0592MHz, 12T模式, 1ms = 921.6 ticks */
    TMOD = (TMOD & 0xF0) | 0x01;   /* Timer0, 16位模式 */
    TH0 = 0xFC;
    TL0 = 0x66;
    TF0 = 0;
    TR0 = 1;
    while (!TF0) { }
    TR0 = 0;
    TF0 = 0;
}

/* 延时 N 毫秒 */
static void delay_ms(unsigned int ms)
{
    while (ms--) {
        delay_1ms();
    }
}

/* 初始化所有IO (所有输出关闭) */
static void io_init(void)
{
    P0 = 0xFF;   /* OUT1~8 关闭 (低电平有效) */
    P2 = 0xFF;   /* OUT9~12 关闭 */
    /* 先写高电平，再把输出脚设为推挽，其余 P2 引脚保留输入用途。 */
    P0M1 = 0x00;
    P0M0 = 0xFF;
    P2M1 &= 0xC3;
    P2M0 |= 0x3C;
    P1 = 0xFF;
    P3 = 0xFF;
    P4 = 0xFF;
}

/* 关闭所有输出 */
static void all_outputs_off(void)
{
    P0 = 0xFF;                      /* OUT1~8 全部关闭 */
    OUT9 = 1;
    OUT10 = 1;
    OUT11 = 1;
    OUT12 = 1;
}

/* 仅允许指定的一路导通。 */
static void select_output(unsigned char index)
{
    all_outputs_off();

    switch (index) {
        case 1:  OUT1  = 0; break;
        case 2:  OUT2  = 0; break;
        case 3:  OUT3  = 0; break;
        case 4:  OUT4  = 0; break;
        case 5:  OUT5  = 0; break;
        case 6:  OUT6  = 0; break;
        case 7:  OUT7  = 0; break;
        case 8:  OUT8  = 0; break;
        case 9:  OUT9  = 0; break;
        case 10: OUT10 = 0; break;
        case 11: OUT11 = 0; break;
        case 12: OUT12 = 0; break;
    }
}

/* 读取所有输入状态 */
static unsigned int read_inputs(void)
{
    unsigned int bits = 0;
    if (!IN1)  bits |= 0x0001;
    if (!IN2)  bits |= 0x0002;
    if (!IN3)  bits |= 0x0004;
    if (!IN4)  bits |= 0x0008;
    if (!IN5)  bits |= 0x0010;
    if (!IN6)  bits |= 0x0020;
    if (!IN7)  bits |= 0x0040;
    if (!IN8)  bits |= 0x0080;
    if (!IN9)  bits |= 0x0100;
    if (!IN10) bits |= 0x0200;
    if (!IN11) bits |= 0x0400;
    if (!IN12) bits |= 0x0800;
    return bits;
}

/* 读取端口状态 */
static void report_port_status(void)
{
    uart_puts("  [PORT] P0=0x");
    uart_hex8(P0);
    uart_puts(" P2=0x");
    uart_hex8(P2);
    uart_puts(" INPUTS=0x");
    uart_hex16(read_inputs());
    uart_puts("\r\n");
}

/* 测试单个输出通道 */
static void test_output_channel(unsigned char channel)
{
    all_outputs_off();
    uart_puts("\r\n  All outputs OFF. Next: OUT");
    uart_dec(channel);
    uart_puts(" in 2 seconds\r\n");
    delay_ms(CHANNEL_OFF_MS);

    select_output(channel);
    delay_ms(TEST_DURATION_MS);
    all_outputs_off();
    uart_puts("  OUT");
    uart_dec(channel);
    uart_puts(" turned OFF. All outputs OFF\r\n");
    report_port_status();
}

/* 主程序 */
void main(void)
{
    unsigned char cycle;
    unsigned char channel;

    EA = 0;              /* 禁用中断 */
    io_init();           /* 初始化IO */
    AUXR &= 0x3E;        /* Timer0/1 使用 12T，UART1 使用 Timer1 */
    uart1_init();        /* 初始化串口 */
    all_outputs_off();

    /* 打印启动信息 */
    uart_puts("\r\n\r\n");
    uart_puts("================================================\r\n");
    uart_puts("  RS485 Optocoupler Output Test Program\r\n");
    uart_puts("================================================\r\n");
    uart_puts("  MCU: STC12C5A60S2 @ 11.0592MHz\r\n");
    uart_puts("  UART: 9600, 8N1\r\n");
    uart_puts("  Test Channels: OUT1 ~ OUT12\r\n");
    uart_puts("  Test Duration: ");
    uart_dec(TEST_DURATION_MS / 1000);
    uart_puts(" seconds per channel\r\n");
    uart_puts("  Test Cycles: ");
    uart_dec(TEST_CYCLE_COUNT);
    uart_puts("\r\n");
    uart_puts("================================================\r\n");
    uart_puts("  ** Connect multimeter to output terminals **\r\n");
    uart_puts("  ** Connect relay loads if needed **\r\n");
    uart_puts("  ** Optocoupler is active LOW **\r\n");
    uart_puts("================================================\r\n");

    uart_puts("  Startup: all outputs OFF\r\n");
    report_port_status();

    /* 循环测试 */
    for (cycle = 1; cycle <= TEST_CYCLE_COUNT; cycle++) {
        uart_puts("\r\n\r\n");
        uart_puts("################################################\r\n");
        uart_puts("#  TEST CYCLE ");
        uart_dec(cycle);
        uart_puts(" of ");
        uart_dec(TEST_CYCLE_COUNT);
        uart_puts("\r\n");
        uart_puts("################################################\r\n");

        /* 测试每个通道 */
        for (channel = 1; channel <= 12; channel++) {
            test_output_channel(channel);
        }

        uart_puts("\r\n");
        uart_puts("  === Cycle ");
        uart_dec(cycle);
        uart_puts(" completed ===\r\n");
    }

    /* 测试完成 */
    uart_puts("\r\n\r\n");
    uart_puts("================================================\r\n");
    uart_puts("  ALL TESTS COMPLETED\r\n");
    uart_puts("================================================\r\n");
    uart_puts("  Total cycles: ");
    uart_dec(TEST_CYCLE_COUNT);
    uart_puts("\r\n");
    uart_puts("  All outputs are now OFF\r\n");
    uart_puts("  Test program will now idle\r\n");
    uart_puts("================================================\r\n");

    /* 保持所有输出关闭并闲置 */
    all_outputs_off();

    while (1) {
        delay_ms(1000);
        uart_putc('.');  /* 心跳指示 */
    }
}

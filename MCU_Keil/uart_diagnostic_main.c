#include "STC12C5A60S2.H"
#include "board.h"

/*
 * UART1 硬件诊断程序
 *
 * 接线：电脑 USB-TTL TXD -> MCU P3.0/RXD
 *       电脑 USB-TTL RXD <- MCU P3.1/TXD
 *       GND 共地
 * 参数：9600, 8 数据位, 无校验, 1 停止位
 *
 * 这个程序故意不启用 ADC、Modbus、UART2 或串口中断，避免其他模块
 * 干扰 UART1 的判断。它用于区分 MCU 串口、板上走线和 CH340K 的问题。
 */

static void diag_send_byte(unsigned char value)
{
    unsigned int timeout = 60000U;
    TI = 0;
    SBUF = value;
    while (!TI && --timeout) { }
    TI = 0;
}

static void diag_send_text(char code *text)
{
    while (*text) diag_send_byte(*text++);
}

static void diag_send_hex(unsigned char value)
{
    unsigned char digit;
    digit = (value >> 4) & 0x0F;
    diag_send_byte(digit < 10 ? ('0' + digit) : ('A' + digit - 10));
    digit = value & 0x0F;
    diag_send_byte(digit < 10 ? ('0' + digit) : ('A' + digit - 10));
}

static void diag_report(void)
{
    diag_send_text("\r\n[REPORT] P3=0x");
    diag_send_hex(P3);
    diag_send_text(" SCON=0x");
    diag_send_hex(SCON);
    diag_send_text(" PCON=0x");
    diag_send_hex(PCON);
    diag_send_text(" TH1=0x");
    diag_send_hex(TH1);
    diag_send_text(" TL1=0x");
    diag_send_hex(TL1);
    diag_send_text("\r\n");
}

static void diag_send_test_pattern(void)
{
    unsigned char i;
    diag_send_text("\r\n[TX_TEST] 55 AA 00 FF 31 32 33 0D 0A\r\n");
    diag_send_byte(0x55);
    diag_send_byte(0xAA);
    diag_send_byte(0x00);
    diag_send_byte(0xFF);
    for (i = 0; i < 3; ++i) diag_send_byte('1' + i);
    diag_send_byte(0x0D);
    diag_send_byte(0x0A);
}

static void diag_send_hex16(unsigned int value)
{
    diag_send_hex((unsigned char)(value >> 8));
    diag_send_hex((unsigned char)value);
}

static void diag_report_io(void)
{
    unsigned int inputs = board_inputs();
    diag_send_text("\r\n[IO] P0=0x");
    diag_send_hex(P0);
    diag_send_text(" P1=0x");
    diag_send_hex(P1);
    diag_send_text(" P2=0x");
    diag_send_hex(P2);
    diag_send_text(" P3=0x");
    diag_send_hex(P3);
    diag_send_text(" P4=0x");
    diag_send_hex(P4);
    diag_send_text(" INPUTS=0x");
    diag_send_hex16(inputs);
    diag_send_text("\r\n");
}

static void diag_report_adc(void)
{
    unsigned char channel;
    unsigned int value;
    diag_send_text("\r\n[ADC]");
    for (channel = 0; channel < 4; ++channel) {
        value = board_adc(channel);
        diag_send_text(" CH");
        diag_send_byte('1' + channel);
        diag_send_text("=0x");
        diag_send_hex16(value);
    }
    diag_send_text("\r\n");
}

static void diag_uart2_init(void)
{
    BRT = 0xFD;
    S2CON = 0x50;
    AUXR |= 0x10;
    RS485_DIR = 0;
}

static void diag_uart2_send_byte(unsigned char value)
{
    unsigned int timeout = 60000U;
    S2CON &= ~0x02;
    S2BUF = value;
    while (!(S2CON & 0x02) && --timeout) { }
    S2CON &= ~0x02;
}

static void diag_rs485_test(void)
{
    RS485_DIR = 1;
    diag_uart2_send_byte(0x55);
    diag_uart2_send_byte(0xAA);
    diag_uart2_send_byte(0x01);
    diag_uart2_send_byte(0x02);
    diag_uart2_send_byte(0x03);
    diag_uart2_send_byte(0x04);
    RS485_DIR = 0;
    diag_send_text("\r\n[RS485_TX] 55 AA 01 02 03 04 sent, DE returned to RX\r\n");
}

static void diag_pulse_output(unsigned char index)
{
    unsigned int mask;
    unsigned int delay;
    if (index >= 12) return;
    mask = (unsigned int)1 << index;
    board_outputs(mask);
    diag_send_text("\r\n[OUT] OUT");
    if (index < 9) diag_send_byte('1' + index);
    else diag_send_byte('1');
    if (index >= 9) diag_send_byte('0' + (index - 9));
    diag_send_text(" active-low for about 300 ms\r\n");
    for (delay = 0; delay < 30000U; ++delay) { }
    board_outputs(0);
    diag_send_text("[OUT] all outputs OFF\r\n");
}

void main(void)
{
    unsigned char value;

    board_init();
    diag_uart2_init();
    P3 |= 0x03;             /* 释放 P3.0/P3.1，作为 UART1 引脚 */
    PCON &= ~0x80;          /* SMOD=0 */
    TMOD = (TMOD & 0x0F) | 0x20; /* Timer1 8 位自动重载 */
    TH1 = 0xFD;             /* 11.0592 MHz, 9600 bit/s, 8N1 */
    TL1 = 0xFD;
    SCON = 0x50;            /* UART1 模式 1，允许接收 */
    TR1 = 1;
    EA = 0;
    RI = 0;
    TI = 0;

    /*
     * 这段启动标志也是 RST 测试标志。按下并释放复位键后，程序会从
     * 这里重新开始，电脑终端应再次收到完整的 BOOT/RESET 标志。
     * RST 是专用输入脚，软件不能把它当作普通 GPIO 直接读电平。
     */
    diag_send_text("\r\n=== MCU UART1 HARDWARE DIAGNOSTIC ===\r\n");
    diag_send_text("[BOOT/RESET] startup code entered\r\n");
    diag_send_text("9600 8N1, P3.0=RXD, P3.1=TXD\r\n");
    diag_send_text("Press and release RST: this BOOT/RESET line must appear again.\r\n");
    diag_send_text("Send ? help, R regs, T UART1 TX, I inputs, A ADC, X RS485, 1-9/U/V/W pulse OUT.\r\n");
    diag_report();

    while (1) {
        if (RI) {
            RI = 0;
            value = SBUF;
            diag_send_text("\r\n[RX] 0x");
            diag_send_hex(value);
            diag_send_text(" '");
            if (value >= 0x20 && value <= 0x7E) diag_send_byte(value);
            else diag_send_byte('.');
            diag_send_text("'\r\n");

            if (value == '?') {
                diag_send_text("[HELP] R regs, T UART1 TX, I inputs, A ADC, X RS485, 1-9/U/V/W OUT pulse\r\n");
            } else if (value == 'R' || value == 'r') {
                diag_report();
            } else if (value == 'T' || value == 't') {
                diag_send_test_pattern();
            } else if (value == 'I' || value == 'i') {
                diag_report_io();
            } else if (value == 'A' || value == 'a') {
                diag_report_adc();
            } else if (value == 'X' || value == 'x') {
                diag_rs485_test();
            } else if (value >= '1' && value <= '9') {
                diag_pulse_output((unsigned char)(value - '1'));
            } else if (value == 'U' || value == 'V' || value == 'W') {
                diag_pulse_output((unsigned char)(value - 'U' + 9));
            } else if (value == 'E' || value == 'e') {
                diag_send_text("[ECHO] next received bytes are shown above\r\n");
            }
        }
    }
}

/*
 * STC12C5A60S2 烧录/运行验证程序
 *
 * 晶振：11.0592 MHz
 * UART1：9600, 8N1，P3.0=RXD，P3.1=TXD
 * OUT1：P0.0，低电平有效
 *
 * 运行后：
 *   - OUT1 每 500 ms 开、关一次
 *   - UART1 每次状态改变发送一行 TEST OUT1=ON/OFF
 *
 * 该文件是独立测试入口，不会修改正式工程的 main.c。
 */
#include "../STC12C5A60S2.H"

sbit OUT1 = P0^0;

static void uart1_init(void)
{
    TMOD = (TMOD & 0x0F) | 0x20; /* Timer1，8 位自动重载 */
    TH1 = 0xFD;                   /* 11.0592 MHz，9600 bit/s */
    TL1 = 0xFD;
    PCON &= ~0x80;                /* SMOD=0 */
    SCON = 0x50;                  /* UART1，8 位，可接收 */
    TR1 = 1;
    TI = 0;
}

static void uart1_putc(unsigned char value)
{
    SBUF = value;
    while (!TI) {
    }
    TI = 0;
}

static void uart1_text(char *text)
{
    while (*text) {
        uart1_putc((unsigned char)*text);
        ++text;
    }
}

static void delay_1ms(void)
{
    /*
     * Timer0 12T 模式下，11.0592 MHz 晶振对应 921.6 kHz。
     * 1 ms 重载值约为 65536-922 = 0xFC66。
     */
    TMOD = (TMOD & 0xF0) | 0x01;  /* Timer0，16 位 */
    TH0 = 0xFC;
    TL0 = 0x66;
    TF0 = 0;
    TR0 = 1;
    while (!TF0) {
    }
    TR0 = 0;
    TF0 = 0;
}

static void delay_500ms(void)
{
    unsigned int i;
    for (i = 0; i < 500; ++i) {
        delay_1ms();
    }
}

void main(void)
{
    unsigned char on = 0;

    EA = 0;             /* 测试程序不使用中断 */
    P0 = 0xFF;          /* 所有输出先关闭，OUT1 为低有效 */
    P1 = 0xFF;
    P2 = 0xFF;
    P3 = 0xFF;
    P4 = 0xFF;
    uart1_init();
    uart1_text("\r\nSTC12C5A60S2 BURN TEST\r\n");

    while (1) {
        if (on) {
            P0 |= 0x01;       /* OUT1 关闭 */
            uart1_text("TEST OUT1=OFF\r\n");
        } else {
            P0 &= (unsigned char)~0x01; /* OUT1 接通 */
            uart1_text("TEST OUT1=ON\r\n");
        }
        on = !on;
        delay_500ms();
    }
}

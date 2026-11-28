#include "STC12C5A60S2.H"

#define INPUT_COUNT 12U
#define STABLE_SAMPLES 3U
#define SAMPLE_TICKS 38U
#define REPORT_TICKS 11520U
#define RELAY_TOGGLE_TICKS 5760U

static volatile unsigned int timer_ticks;
static unsigned int relay_ticks;

/* Physical OUT1 is active low on this board. */
sbit RELAY_OUT1 = P0^3;

/* Physical EXT_IN1 through EXT_IN12, after LTV-846S pin pairing. */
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

static void init_board(void)
{
    EA = 0;
    P0 = 0xFF;
    P2 = 0xFF;
    P3 = 0xFF;
    P4 = 0xFF;
    P0M1 = 0x00;
    P0M0 = 0xFF;
    P2M0 = 0x3C;
    P2M1 = 0xC3;
    P3M0 &= 0x43;
    P3M1 = (P3M1 & 0x43) | 0xBC;
    P4M0 &= 0xEC;
    P4M1 |= 0x13;

    AUXR &= 0x3E; /* Timer0 and Timer1 use 12T. UART1 uses Timer1. */
    PCON &= 0x7F;
    TMOD = 0x22;
    TH1 = 0xFD;
    TL1 = 0xFD;
    SCON = 0x50;
    TR1 = 1;
    /* Auto-reload every 240 clocks at 921600 Hz: 3840 ticks/s. */
    TH0 = 16;
    TL0 = 16;
    TF0 = 0;
    ET0 = 1;
    TR0 = 1;
    EA = 1;
}

void timer0_isr(void) interrupt 1
{
    ++timer_ticks;
    if (++relay_ticks == RELAY_TOGGLE_TICKS) {
        relay_ticks = 0;
        RELAY_OUT1 = !RELAY_OUT1;
    }
}

static unsigned int clock_now(void)
{
    unsigned int ticks;
    ET0 = 0;
    ticks = timer_ticks;
    ET0 = 1;
    return ticks;
}

static void uart_putc(unsigned char ch)
{
    SBUF = ch;
    while (!TI) { }
    TI = 0;
}

static unsigned int read_inputs(void)
{
    unsigned int levels = 0;
    if (IN1)  levels |= 0x001;
    if (IN2)  levels |= 0x002;
    if (IN3)  levels |= 0x004;
    if (IN4)  levels |= 0x008;
    if (IN5)  levels |= 0x010;
    if (IN6)  levels |= 0x020;
    if (IN7)  levels |= 0x040;
    if (IN8)  levels |= 0x080;
    if (IN9)  levels |= 0x100;
    if (IN10) levels |= 0x200;
    if (IN11) levels |= 0x400;
    if (IN12) levels |= 0x800;
    return levels;
}

static void uart_puts(const char code *text)
{
    while (*text) {
        uart_putc(*text++);
    }
}

static void send_levels(unsigned int levels, unsigned int raw)
{
    unsigned char channel;
    unsigned char digit;
    unsigned char raw_check = raw & 0x31U; /* IN1, IN5, IN6 */
    uart_puts("\r\n/**************************************/\r\n");
    for (channel = 1; channel <= INPUT_COUNT; ++channel) {
        uart_puts("input");
        digit = channel;
        if (digit >= 10U) {
            uart_putc('1');
            digit -= 10U;
        }
        uart_putc('0' + digit);
        if (channel < 10U) {
            uart_putc(' ');
        }
        uart_puts(" : ");
        uart_putc((levels & 1U) ? '1' : '0');
        uart_puts("\r\n");
        levels >>= 1;
    }
    uart_puts("raw P4.1=");
    uart_putc((raw_check & 0x01U) ? '1' : '0');
    uart_puts("  P2.1=");
    uart_putc((raw_check & 0x10U) ? '1' : '0');
    uart_puts("  P2.0=");
    uart_putc((raw_check & 0x20U) ? '1' : '0');
    uart_puts("\r\n");
}

/* Keep this polling loop below the C51 global optimization levels. */
#pragma OPTIMIZE (5)
void main(void)
{
    unsigned char consecutive[INPUT_COUNT];
    unsigned char i;
    unsigned int stable = 0x0FFF; /* Unpowered inputs read high. */
    unsigned int raw = 0x0FFF;
    unsigned int previous;
    unsigned int mask;
    unsigned int now;
    unsigned int last_sample;
    unsigned int last_report;

    init_board();
    for (i = 0; i < INPUT_COUNT; ++i) {
        consecutive[i] = 0;
    }
    last_sample = last_report = clock_now();

    while (1) {
        now = clock_now();
        previous = stable;
        if ((unsigned int)(now - last_sample) >= SAMPLE_TICKS) {
            last_sample = now;
            raw = read_inputs();
            for (i = 0, mask = 1; i < INPUT_COUNT; ++i, mask <<= 1) {
                if (!((raw ^ stable) & mask)) {
                    consecutive[i] = 0;
                } else if (++consecutive[i] >= STABLE_SAMPLES) {
                    consecutive[i] = 0;
                    stable ^= mask;
                }
            }
        }
        if (stable != previous || (unsigned int)(now - last_report) >= REPORT_TICKS) {
            send_levels(stable, raw);
            last_report = clock_now();
        }
    }
}

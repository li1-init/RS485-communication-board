#include "STC12C5A60S2.H"
#include "serial.h"
#include "timer.h"

#define SLAVE_ID 1
#define RX_CAPACITY 8
#define FIRMWARE_VERSION 0x0202
#define ADC_STEP_MS 500U
#define ADC_CYCLE_STEPS 40U

static xdata unsigned char response[47];
static unsigned int outputs;
static unsigned char commands;
static unsigned int failsafe_seconds = 5;
static unsigned int last_request;
static unsigned short adc_last_step;
static unsigned char adc_step;

static void advance_adc_demo(unsigned short now)
{
    unsigned short elapsed = (unsigned short)(now - adc_last_step);
    unsigned int steps = elapsed / ADC_STEP_MS;
    if (steps) {
        adc_last_step += steps * ADC_STEP_MS;
        adc_step = (unsigned char)((adc_step + steps) % ADC_CYCLE_STEPS);
    }
}

static unsigned int adc_demo_sample(unsigned int index)
{
    unsigned int channel = index / 5U;
    unsigned int step = (adc_step + channel * 9U) % ADC_CYCLE_STEPS;
    if (step > 20U) step = ADC_CYCLE_STEPS - step;
    return 20U + step * 48U + index % 5U;
}

static unsigned int crc16(unsigned char *buf, unsigned char length)
{
    unsigned int crc = 0xFFFF;
    unsigned char shift;
    while (length--) {
        crc ^= *buf++;
        for (shift = 0; shift < 8; ++shift)
            crc = (crc & 1) ? (crc >> 1) ^ 0xA001 : crc >> 1;
    }
    return crc;
}

static void reply(unsigned char port, unsigned char length)
{
    unsigned int crc = crc16(response, length);
    response[length] = (unsigned char)crc;
    response[length + 1] = (unsigned char)(crc >> 8);
    serial_send(port, response, length + 2);
}

static void exception_reply(unsigned char port, unsigned char fn,
                            unsigned char error)
{
    response[0] = SLAVE_ID;
    response[1] = fn | 0x80;
    response[2] = error;
    reply(port, 3);
}

static void handle_frame(unsigned char port, unsigned char *request)
{
    unsigned int requested_crc;
    unsigned int address;
    unsigned int count;
    unsigned int value;
    unsigned int i;
    unsigned char fn = request[1];
    unsigned char bytes;

    if (request[0] != SLAVE_ID) return;
    requested_crc = request[6] | ((unsigned int)request[7] << 8);
    if (crc16(request, 6) != requested_crc) return;
    last_request = timer_now();
    address = ((unsigned int)request[2] << 8) | request[3];
    count = ((unsigned int)request[4] << 8) | request[5];
    response[0] = SLAVE_ID;
    response[1] = fn;

    if (fn == 1 || fn == 2) {
        unsigned int limit = (fn == 1) ? 17 : 24;
        if (!count || address >= limit || count > limit - address) {
            exception_reply(port, fn, 2);
            return;
        }
        bytes = (unsigned char)((count + 7) / 8);
        response[2] = bytes;
        for (i = 0; i < bytes; ++i) response[3 + i] = 0;
        for (i = 0; i < count; ++i) {
            value = address + i;
            if ((fn == 1 && value < 6 && (outputs & (1U << value))) ||
                (fn == 1 && value >= 12 && (commands & (1U << (value - 12)))) ||
                (fn == 2 && value < 5 && (commands & (1U << value))) ||
                (fn == 2 && ((value >= 12 && !(value & 1)) ||
                             (value >= 5 && value < 12 && (value & 1))))) {
                response[3 + i / 8] |= (unsigned char)(1U << (i % 8));
            }
        }
        reply(port, (unsigned char)(3 + bytes));
        return;
    }

    if (fn == 3 || fn == 4) {
        unsigned int limit = (fn == 3) ? 4 : 21;
        if (!count || address >= limit || count > limit - address) {
            exception_reply(port, fn, 2);
            return;
        }
        response[2] = (unsigned char)(count * 2);
        for (i = 0; i < count; ++i) {
            if (fn == 3) {
                value = (address + i == 0) ? FIRMWARE_VERSION :
                        (address + i == 1) ? SLAVE_ID :
                        (address + i == 2) ? failsafe_seconds : 1;
            } else {
                value = (address + i < 20) ? adc_demo_sample(address + i) : 3;
            }
            response[3 + i * 2] = (unsigned char)(value >> 8);
            response[4 + i * 2] = (unsigned char)value;
        }
        reply(port, (unsigned char)(3 + count * 2));
        return;
    }

    if (fn == 5) {
        if (count != 0 && count != 0xFF00) {
            exception_reply(port, fn, 3);
            return;
        }
        if (address >= 6 && address < 12) {
            exception_reply(port, fn, 2);
            return;
        }
        if (address < 6) {
            if (count) outputs |= 1U << address;
            else outputs &= ~(1U << address);
        } else if (address >= 12 && address < 17) {
            if (count) commands |= 1U << (address - 12);
            else commands &= ~(1U << (address - 12));
        } else {
            exception_reply(port, fn, 2);
            return;
        }
        for (i = 0; i < 6; ++i) response[i] = request[i];
        reply(port, 6);
        return;
    }

    if (fn == 6) {
        if (address != 2 || count < 2 || count > 30) {
            exception_reply(port, fn, address != 2 ? 2 : 3);
            return;
        }
        failsafe_seconds = count;
        for (i = 0; i < 6; ++i) response[i] = request[i];
        reply(port, 6);
        return;
    }
    exception_reply(port, fn, 1);
}

void main(void)
{
    unsigned char request[RX_CAPACITY];
    unsigned char port;
    unsigned char count;
    P0 = 0xFF;
    P1 = 0xFF;
    P2 = 0xFF;
    P3 = 0xFF;
    P4 = 0xFF;
    P1 &= 0xFE; /* RS485 direction: receive until replying. */
    AUXR1 &= ~0x10; /* UART2 on P1.2/P1.3, as wired on the board. */
    timer_init();
    serial_init();
    serial_start();
    adc_last_step = timer_now();
    outputs = 0;
    commands = 0;
    while (1) {
        advance_adc_demo(timer_now());
        if ((outputs || commands) &&
            (unsigned int)(timer_now() - last_request) >= failsafe_seconds * 1000U) {
            outputs = 0;
            commands = 0;
        }
        for (port = SERIAL_PORT_USB; port <= SERIAL_PORT_RS485; ++port) {
            count = serial_take_frame(port, request, RX_CAPACITY);
            if (count == 8) handle_frame(port, request);
        }
    }
}



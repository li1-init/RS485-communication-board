#include "modbus.h"
#include "adc.h"
#include "board.h"
#include "serial.h"
#include "timer.h"

#define MODBUS_RESPONSE_CAPACITY 47

static xdata unsigned char response[MODBUS_RESPONSE_CAPACITY];
static unsigned int direct_outputs;
static unsigned char commands;
static unsigned char slave_id = MODBUS_SLAVE_DEFAULT;
static unsigned int failsafe_ms = MODBUS_FAILSAFE_DEFAULT_MS;
static unsigned int last_valid_request;
static unsigned int last_owner_request;
static unsigned char online;
static unsigned char control_port = 0xFF;

static unsigned int crc16(const unsigned char *bytes, unsigned char count)
{
    unsigned int crc = 0xFFFF;
    unsigned char shift;
    while (count--) {
        crc ^= *bytes++;
        for (shift = 0; shift < 8; ++shift)
            crc = (crc & 1) ? (crc >> 1) ^ 0xA001 : crc >> 1;
    }
    return crc;
}

static void send_frame(unsigned char port, unsigned char *frame,
                       unsigned char count)
{
    unsigned int crc = crc16(frame, count);
    frame[count] = (unsigned char)crc;
    frame[count + 1] = (unsigned char)(crc >> 8);
    serial_send(port, frame, count + 2);
}

static void exception(unsigned char port, unsigned char fn,
                      unsigned char error)
{
    response[0] = slave_id;
    response[1] = fn | 0x80;
    response[2] = error;
    send_frame(port, response, 3);
}

static unsigned int input_bits(void)
{
    return commands | ((board_inputs() & 0x7F) << 5);
}

static void handle_request(unsigned char port, const unsigned char *request,
                           unsigned char length)
{
    unsigned int crc, address, count, value, i, bytes, bits, physical;
    unsigned char fn, broadcast, active;
    if (length != 8) return;
    broadcast = request[0] == 0;
    if (request[0] != slave_id && !broadcast) return;
    crc = request[6] | ((unsigned int)request[7] << 8);
    if (crc16(request, 6) != crc) return;
    fn = request[1];
    if (broadcast && fn != 5 && fn != 6) return;
    address = ((unsigned int)request[2] << 8) | request[3];
    count = ((unsigned int)request[4] << 8) | request[5];
    last_valid_request = timer_now();
    online = 1;
    if (control_port == port) last_owner_request = timer_now();
    response[0] = slave_id;
    response[1] = fn;

    if (fn == 1 || fn == 2) {
        if (!count || count > (fn == 1 ? 17 : 24)) {
            exception(port, fn, 3);
            return;
        }
        if (address >= (fn == 1 ? 17 : 24) ||
            count > (fn == 1 ? 17 : 24) - address) {
            exception(port, fn, 2);
            return;
        }
        bits = input_bits();
        physical = board_inputs();
        bytes = (count + 7) / 8;
        response[2] = (unsigned char)bytes;
        for (i = 0; i < bytes; ++i) response[3 + i] = 0;
        for (i = 0; i < count; ++i) {
            value = address + i;
            if (fn == 2 && value >= 12)
                active = (physical & (1U << (value - 12))) != 0;
            else if (fn == 2)
                active = (bits & (1U << value)) != 0;
            else if (value < 12)
                active = (direct_outputs & (1U << value)) != 0;
            else
                active = (commands & (1U << (value - 12))) != 0;
            if (active)
                response[3 + i / 8] |= (unsigned char)(1U << (i % 8));
        }
        send_frame(port, response, (unsigned char)(3 + bytes));
        return;
    }

    if (fn == 4 || fn == 3) {
        if (!count || count > (fn == 4 ? 21 : 4)) {
            exception(port, fn, 3);
            return;
        }
        if (address >= (fn == 4 ? 21 : 4) ||
            count > (fn == 4 ? 21 : 4) - address) {
            exception(port, fn, 2);
            return;
        }
        response[2] = (unsigned char)(count * 2);
        for (i = 0; i < count; ++i) {
            if (fn == 4) {
                value = address + i < 20
                      ? adc_sample((unsigned char)(address + i))
                      : (adc_is_valid() ? 1 : 0) | (online ? 2 : 0)
                        | (control_port != 0xFF ? 4 : 0);
            } else {
                switch (address + i) {
                case 0: value = MODBUS_FIRMWARE_VERSION; break;
                case 1: value = slave_id; break;
                case 2: value = failsafe_ms / 1000; break;
                default: value = 1; break;
                }
            }
            response[3 + i * 2] = (unsigned char)(value >> 8);
            response[4 + i * 2] = (unsigned char)value;
        }
        send_frame(port, response, (unsigned char)(3 + count * 2));
        return;
    }

    if (fn == 5) {
        if (count != 0 && count != 0xFF00) {
            if (!broadcast) exception(port, fn, 3);
            return;
        }
        if (address >= 6 && address < 12) {
            if (!broadcast) exception(port, fn, 2);
            return;
        }
        if (address >= 17) {
            if (!broadcast) exception(port, fn, 2);
            return;
        }
        if (count && control_port != 0xFF && control_port != port) {
            if (!broadcast) exception(port, fn, 6);
            return;
        }
        if (count && control_port == 0xFF) {
            control_port = port;
            last_owner_request = timer_now();
        }
        if (address < 6) {
            if (count) direct_outputs |= 1U << address;
            else direct_outputs &= ~(1U << address);
            board_outputs(direct_outputs);
        } else if (address >= 12 && address < 17) {
            if (count) commands |= 1U << (address - 12);
            else commands &= ~(1U << (address - 12));
        } else {
            if (!broadcast) exception(port, fn, 2);
            return;
        }
        if (!direct_outputs && !commands) control_port = 0xFF;
        if (!broadcast) {
            for (i = 0; i < 6; ++i) response[i] = request[i];
            send_frame(port, response, 6);
        }
        return;
    }

    if (fn == 6) {
        if (control_port != 0xFF && control_port != port) {
            if (!broadcast) exception(port, fn, 6);
            return;
        }
        if (address != 2 || count < 2 || count > 30) {
            if (!broadcast) exception(port, fn, address != 2 ? 2 : 3);
            return;
        }
        failsafe_ms = count * 1000U;
        if (!broadcast) {
            for (i = 0; i < 6; ++i) response[i] = request[i];
            send_frame(port, response, 6);
        }
        return;
    }
    if (!broadcast) exception(port, fn, 1);
}

void modbus_init(void)
{
    direct_outputs = 0;
    commands = 0;
    slave_id = MODBUS_SLAVE_DEFAULT;
    failsafe_ms = MODBUS_FAILSAFE_DEFAULT_MS;
    last_valid_request = 0;
    last_owner_request = 0;
    online = 0;
    control_port = 0xFF;
    board_outputs(0);
}

void modbus_task(void)
{
    unsigned int now = timer_now();
    if (control_port != 0xFF &&
        (unsigned int)(now - last_owner_request) >= failsafe_ms) {
        direct_outputs = 0;
        commands = 0;
        board_outputs(0);
        control_port = 0xFF;
    }
    if (online && (unsigned int)(now - last_valid_request) >= failsafe_ms)
        online = 0;
}

void modbus_poll(unsigned char port)
{
    unsigned char request[SERIAL_RX_CAPACITY];
    unsigned char count = serial_take_frame(port, request, sizeof(request));
    if (count) handle_request(port, request, count);
}

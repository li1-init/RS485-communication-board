#include "modbus.h"
#include "adc.h"
#include "board.h"
#include "serial.h"
#include "timer.h"

#define MODBUS_RESPONSE_CAPACITY 47
#define COMMAND_COUNT 5U        /* 兼容现有 Qt 上位机的五个软件命令线圈。 */
#define COMMAND_FIRST 12U       /* FC01/FC05 软件命令起始零基地址。 */
#define RESULT_FIRST 4U         /* FC03 从地址 4 开始读取五个最近结果。 */
#define HOLDING_COUNT (RESULT_FIRST + COMMAND_COUNT) /* 当前可读保持寄存器数量。 */
#define SIM_DURATION_MS 600U    /* 模拟等待加保持时间；不驱动物理输出。 */

typedef enum
{
    COMMAND_IDLE = 0,            /* 本次上电尚无结果。 */
    COMMAND_RUNNING = 1,         /* 已接受，等待模拟动作结束。 */
    COMMAND_DONE = 2,            /* 模拟动作正常完成。 */
    COMMAND_ABORTED = 3          /* 被 OFF 或链路保护取消，不能当作完成。 */
} CommandResult;

typedef struct
{
    unsigned int started_ms;      /* 启动时刻，单位毫秒，按差值跨回绕。 */
    CommandResult result;         /* 保留最近结果，避免快速动作结束后被慢轮询错过。 */
} CommandState;

static xdata unsigned char response[MODBUS_RESPONSE_CAPACITY];
static unsigned char commands;
static CommandState command_state[COMMAND_COUNT]; /* 按软件命令编号保存五组状态。 */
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

/**
 * @brief 更新某个软件命令；执行期间的重复 ON 不重置计时。
 * @param index 已校验的软件命令索引 0～4。
 * @param value FC05 已校验的 FF00 或 0000。
 */
static void set_command(unsigned char index, unsigned int value)
{
    unsigned char mask = (unsigned char)(1U << index); /* 只修改当前命令的线圈。 */

    if (value == 0U) {                                     /* 安全初始化和取消都使用 OFF。 */
        if (commands & mask) {                            /* 只把仍在运行的动作标为取消。 */
            commands &= (unsigned char)~mask;             /* 清除运行位，供 FC01 读回。 */
            command_state[index].result = COMMAND_ABORTED; /* 保留取消结果。 */
        }
    } else if (!(commands & mask)) {                       /* 空闲时才接受新的 ON。 */
        command_state[index].started_ms = timer_now();     /* 从本次接受命令开始计时。 */
        command_state[index].result = COMMAND_RUNNING;     /* 回包仅表示请求接受。 */
        commands |= mask;                                  /* 上位机可轮询到运行状态。 */
    }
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
                active = 0U; /* 联调固件不允许任何物理输出导通。 */
            else
                active = (commands & (1U << (value - 12))) != 0;
            if (active)
                response[3 + i / 8] |= (unsigned char)(1U << (i % 8));
        }
        send_frame(port, response, (unsigned char)(3 + bytes));
        return;
    }

    if (fn == 4 || fn == 3) {
        if (!count || count > (fn == 4 ? 21 : HOLDING_COUNT)) {
            exception(port, fn, 3);
            return;
        }
        if (address >= (fn == 4 ? 21 : HOLDING_COUNT) ||
            count > (fn == 4 ? 21 : HOLDING_COUNT) - address) {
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
                case 3: value = 1; break; /* 保留原协议映射版本字段。 */
                default: value = command_state[address + i - RESULT_FIRST].result; break; /* 报告对应命令的最近结果。 */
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
        if (address < COMMAND_FIRST && count) { /* 拒绝物理输出 ON，仍允许连接时发 OFF。 */
            if (!broadcast) exception(port, fn, 2); /* 联调版不提供物理开通地址。 */
            return; /* 也不允许测试请求取得实际输出控制权。 */
        }
        if (broadcast && count) return; /* 模拟启动必须有明确的从站及应答。 */
        if (count && control_port != 0xFF && control_port != port) {
            if (!broadcast) exception(port, fn, 6);
            return;
        }
        if (count && control_port == 0xFF) {
            control_port = port;
            last_owner_request = timer_now();
        }
        if (address < 6) {
            board_outputs_off(); /* 回应连接时发送的安全 OFF，始终全关。 */
        } else if (address >= 12 && address < 17) {
            set_command((unsigned char)(address - COMMAND_FIRST), count); /* 只调度模拟动作。 */
        } else {
            if (!broadcast) exception(port, fn, 2);
            return;
        }
        if (!commands) control_port = 0xFF; /* 已无动作占用控制权。 */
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
    unsigned char index; /* 逐个初始化五个命令的结果及时间字段。 */
    for (index = 0U; index < COMMAND_COUNT; ++index) {
        command_state[index].started_ms = 0U; /* 空闲状态下起点不参与计时。 */
        command_state[index].result = COMMAND_IDLE; /* 避免把复位误报为正常完成。 */
    }
    commands = 0;
    slave_id = MODBUS_SLAVE_DEFAULT;
    failsafe_ms = MODBUS_FAILSAFE_DEFAULT_MS;
    last_valid_request = 0;
    last_owner_request = 0;
    online = 0;
    control_port = 0xFF;
    board_outputs_off(); /* 上电时保持所有物理输出关闭。 */
}

void modbus_task(void)
{
    unsigned int now = timer_now();
    unsigned char index; /* 轮询五个软件动作，不阻塞 ADC 和 Modbus。 */
    if (control_port != 0xFF &&
        (unsigned int)(now - last_owner_request) >= failsafe_ms) {
        for (index = 0U; index < COMMAND_COUNT; ++index) {
            set_command(index, 0U); /* 链路失效时把仍在跑的动作标为取消。 */
        }
        board_outputs_off(); /* 通信保护再次明确关闭物理输出。 */
        control_port = 0xFF;
    }
    for (index = 0U; index < COMMAND_COUNT; ++index) {
        if (command_state[index].result == COMMAND_RUNNING &&
            (unsigned int)(now - command_state[index].started_ms) >= SIM_DURATION_MS) {
            command_state[index].result = COMMAND_DONE; /* 保留完成结果，供 FC03 查询。 */
            commands &= (unsigned char)~(1U << index);    /* FC01 同步反映运行位已关闭。 */
        }
    }
    if (!commands) control_port = 0xFF; /* 正常结束最后一个动作后释放控制权。 */
    if (online && (unsigned int)(now - last_valid_request) >= failsafe_ms)
        online = 0;
}

void modbus_poll(unsigned char port)
{
    unsigned char request[SERIAL_RX_CAPACITY];
    unsigned char count = serial_take_frame(port, request, sizeof(request));
    if (count) handle_request(port, request, count);
}

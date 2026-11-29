/** @file modbus.c
 * @brief 接收并确认上位机对 OUT0～OUT3 的 Modbus RTU FC05 写入。
 */
#include "modbus.h"
#include "board.h"
#include "serial.h"

#define MODBUS_SLAVE_ADDRESS 1U /* 上位机默认从站地址。 */
#define MODBUS_WRITE_SINGLE_COIL 0x05U /* 标准 Modbus FC05。 */
#define MODBUS_EXCEPTION_BIT 0x80U /* 异常响应功能码标志。 */
#define MODBUS_FRAME_SIZE 8U /* FC05 请求长度固定为 8 字节。 */
#define MODBUS_EXCEPTION_SIZE 5U /* 异常响应为地址、功能码、异常码和 CRC。 */
#define MODBUS_HOST_OUTPUTS 4U /* 本阶段只接受 OUT0～OUT3。 */
#define MODBUS_FRAME_GAP_TICKS 15UL /* 3840 Hz 下约 3.91 ms，超过 3.5 字符间隔。 */
#define MODBUS_TURNAROUND_TICKS 15UL /* 回包前留出 RTU 帧间静默时间。 */

static uint8_t g_frame[MODBUS_FRAME_SIZE]; /* 当前正在接收的固定长度请求帧。 */
static uint8_t g_frame_length; /* 已接收的请求字节数。 */
static uint32_t g_last_byte_at; /* 上一字节到达的硬件节拍。 */

/** @brief 计算 Modbus CRC16，结果线上低字节先发送。
 */
static uint16_t modbus_crc16(const uint8_t *bytes, uint8_t length)
{
    uint16_t crc = 0xFFFFU; /* RTU CRC16 初始值。 */
    uint8_t index; /* 输入字节索引。 */
    uint8_t bit_index; /* 每字节处理 8 位。 */

    for (index = 0U; index < length; ++index) /* 从站地址到数据区逐字节计算。 */
    {
        crc ^= bytes[index]; /* 当前字节进入 CRC 低位。 */
        for (bit_index = 0U; bit_index < 8U; ++bit_index) /* 逐位使用反射多项式 0xA001。 */
        {
            if ((crc & 1U) != 0U) /* 低位为 1 时应用多项式。 */
            {
                crc = (uint16_t)((crc >> 1U) ^ 0xA001U);
            }
            else /* 低位为 0 时仅右移。 */
            {
                crc >>= 1U;
            }
        }
    }
    return crc; /* 调用者按低字节、高字节写入帧尾。 */
}

/** @brief 等待 RTU 帧间隔后发送一个响应帧。
 */
static void send_response(const uint8_t *bytes, uint8_t length)
{
    uint32_t started_at = Board_Now(); /* 用连续硬件节拍控制响应周转间隔。 */

    while ((uint32_t)(Board_Now() - started_at) < MODBUS_TURNAROUND_TICKS) /* 保证请求和响应之间有静默间隔。 */
    {
    }
    Serial_SendBytes(bytes, length); /* UART 超时不伪装成已发送成功。 */
}

/** @brief 构造标准 Modbus 异常响应。
 */
static void send_exception(uint8_t function, uint8_t exception_code)
{
    uint8_t response[MODBUS_EXCEPTION_SIZE]; /* 固定 5 字节异常帧。 */
    uint16_t crc; /* 三字节 Modbus 异常数据的 CRC。 */

    response[0] = MODBUS_SLAVE_ADDRESS; /* 应答本机从站地址。 */
    response[1] = (uint8_t)(function | MODBUS_EXCEPTION_BIT); /* 设置异常功能码标志。 */
    response[2] = exception_code; /* 返回非法功能、地址或数据值。 */
    crc = modbus_crc16(response, 3U); /* CRC 不包含帧尾自身。 */
    response[3] = (uint8_t)(crc & 0x00FFU); /* Modbus RTU CRC 低字节先行。 */
    response[4] = (uint8_t)(crc >> 8U); /* CRC 高字节后行。 */
    send_response(response, MODBUS_EXCEPTION_SIZE); /* 等待总线静默后回包。 */
}

/** @brief 校验并处理一条 8 字节请求。
 */
static void process_frame(void)
{
    uint16_t crc; /* 请求数据区的计算 CRC。 */
    uint16_t address; /* 零起始线圈地址。 */
    uint16_t value; /* FC05 线圈值，只接受 0xFF00 或 0x0000。 */
    bool enabled; /* 转换为板级 API 使用的开启状态。 */

    if (g_frame_length != MODBUS_FRAME_SIZE) /* 长度不符时静默丢弃。 */
    {
        return;
    }
    if ((g_frame[0] != MODBUS_SLAVE_ADDRESS) ||
        ((g_frame[1] & MODBUS_EXCEPTION_BIT) != 0U)) /* 忽略其他站号和异常请求。 */
    {
        return;
    }
    crc = modbus_crc16(g_frame, 6U); /* 地址至线圈值共 6 字节。 */
    if ((g_frame[6] != (uint8_t)(crc & 0x00FFU)) ||
        (g_frame[7] != (uint8_t)(crc >> 8U))) /* CRC 错误不得动作或应答。 */
    {
        return;
    }
    if (g_frame[1] != MODBUS_WRITE_SINGLE_COIL) /* 当前仅实现 FC05 输出控制。 */
    {
        send_exception(g_frame[1], 0x01U); /* Illegal Function。 */
        return;
    }

    address = ((uint16_t)g_frame[2] << 8U) | g_frame[3]; /* FC05 线圈地址高字节在前。 */
    value = ((uint16_t)g_frame[4] << 8U) | g_frame[5]; /* FC05 线圈值高字节在前。 */
    if (address >= MODBUS_HOST_OUTPUTS) /* 不允许远程访问实体按钮动作输出。 */
    {
        send_exception(g_frame[1], 0x02U); /* Illegal Data Address。 */
        return;
    }
    if ((value != 0xFF00U) && (value != 0x0000U)) /* FC05 只接受标准 ON/OFF 编码。 */
    {
        send_exception(g_frame[1], 0x03U); /* Illegal Data Value。 */
        return;
    }

    enabled = (value == 0xFF00U); /* 标准 FC05 ON 值转为布尔状态。 */
    if (!Board_SetHostOutput((uint8_t)address, enabled)) /* 只有硬件状态提交成功才确认。 */
    {
        send_exception(g_frame[1], 0x02U); /* 板级保护再次拒绝非法地址。 */
        return;
    }
    send_response(g_frame, MODBUS_FRAME_SIZE); /* FC05 成功响应按规范回显原请求。 */
}

/** @brief 轮询 UART1，按 3.5 字符间隔丢弃不完整帧。
 */
void Modbus_Poll(void)
{
    uint8_t value; /* 本轮从 UART1 取得的字符。 */
    uint32_t now; /* 当前硬件节拍快照。 */

    while (Serial_TryReadByte(&value)) /* 主循环尽快清空 UART 接收缓冲。 */
    {
        now = Board_Now(); /* 保存本字节到达附近的硬件时间。 */
        if ((g_frame_length != 0U) &&
            ((uint32_t)(now - g_last_byte_at) >= MODBUS_FRAME_GAP_TICKS)) /* 新帧开始前丢弃不完整旧帧。 */
        {
            g_frame_length = 0U; /* 旧帧超时，不可执行。 */
        }
        if (g_frame_length < MODBUS_FRAME_SIZE) /* 固定缓冲区内追加新字节。 */
        {
            g_frame[g_frame_length] = value; /* 保存 RTU 字节。 */
            ++g_frame_length; /* 更新当前帧长度。 */
            g_last_byte_at = now; /* 下一字节应在帧间隔前到达。 */
        }
        if (g_frame_length == MODBUS_FRAME_SIZE) /* FC05 请求达到固定长度。 */
        {
            process_frame(); /* 校验后执行或回复异常。 */
            g_frame_length = 0U; /* 下一帧从空缓冲开始。 */
        }
    }
}

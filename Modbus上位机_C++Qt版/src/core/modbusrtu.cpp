#include "core/modbusrtu.h"

#include <QDateTime>

#include <algorithm>
#include <cmath>

namespace monitor {

namespace {

void validateRequest(int slave, int address, int count = 1,
                     int maximumCount = 125)
{
    if (slave < 1 || slave > 247) {
        throw std::invalid_argument("从站地址必须在 1～247 之间");
    }
    if (address < 0 || address > 0xFFFF) {
        throw std::invalid_argument("寄存器地址必须在 0～65535 之间");
    }
    if (count < 1 || count > maximumCount) {
        throw std::invalid_argument(
            QStringLiteral("读取数量必须在 1～%1 之间").arg(maximumCount)
                .toStdString());
    }
    if (address + count > 0x10000) {
        throw std::invalid_argument("起始地址加数量不能超过 65536");
    }
}

void appendU16(QByteArray &result, int value)
{
    result.append(static_cast<char>((value >> 8) & 0xFF));
    result.append(static_cast<char>(value & 0xFF));
}

int readU16(const QByteArray &data, int offset)
{
    return (static_cast<unsigned char>(data.at(offset)) << 8)
        | static_cast<unsigned char>(data.at(offset + 1));
}

} // namespace

quint16 crc16(const QByteArray &data)
{
    quint16 crc = 0xFFFF;
    for (char byte : data) {
        crc ^= static_cast<unsigned char>(byte);
        for (int bit = 0; bit < 8; ++bit) {
            crc = (crc & 1) ? static_cast<quint16>((crc >> 1) ^ 0xA001)
                            : static_cast<quint16>(crc >> 1);
        }
    }
    return crc;
}

QByteArray frame(const QByteArray &payload)
{
    QByteArray result = payload;
    const quint16 crc = crc16(payload);
    result.append(static_cast<char>(crc & 0xFF));
    result.append(static_cast<char>((crc >> 8) & 0xFF));
    return result;
}

QByteArray checkFrame(const QByteArray &data)
{
    if (data.size() < 4) {
        throw ModbusProtocolError(QStringLiteral("帧长度不足"));
    }
    const int expected = static_cast<unsigned char>(data.at(data.size() - 2))
        | (static_cast<unsigned char>(data.at(data.size() - 1)) << 8);
    if (crc16(data.first(data.size() - 2)) != expected) {
        throw ModbusProtocolError(QStringLiteral("Modbus CRC 校验失败"));
    }
    return data.first(data.size() - 2);
}

QByteArray readBits(int slave, int function, int address, int count)
{
    if (function < 1 || function > 4) {
        throw std::invalid_argument("不支持的读取功能码");
    }
    validateRequest(slave, address, count,
                    function <= 2 ? 2000 : 125);
    QByteArray payload;
    payload.reserve(6);
    payload.append(static_cast<char>(slave));
    payload.append(static_cast<char>(function));
    appendU16(payload, address);
    appendU16(payload, count);
    return frame(payload);
}

QByteArray readHoldingRegisters(int slave, int address, int count)
{
    return readBits(slave, 3, address, count);
}

QByteArray readInputRegisters(int slave, int address, int count)
{
    return readBits(slave, 4, address, count);
}

QByteArray readDiscreteInputs(int slave, int address, int count)
{
    return readBits(slave, 2, address, count);
}

QByteArray readCoils(int slave, int address, int count)
{
    return readBits(slave, 1, address, count);
}

QByteArray writeSingleCoil(int slave, int address, bool on)
{
    validateRequest(slave, address);
    QByteArray payload;
    payload.reserve(6);
    payload.append(static_cast<char>(slave));
    payload.append(char(5));
    appendU16(payload, address);
    appendU16(payload, on ? 0xFF00 : 0x0000);
    return frame(payload);
}

QByteArray parseException(const QByteArray &data, int expectedSlave)
{
    const QByteArray payload = checkFrame(data);
    if (payload.size() < 2) {
        throw ModbusProtocolError(QStringLiteral("响应长度不足"));
    }
    const int slave = static_cast<unsigned char>(payload.at(0));
    if (expectedSlave >= 0 && slave != expectedSlave) {
        throw ModbusProtocolError(
            QStringLiteral("从站地址不匹配：期望 %1，收到 %2")
                .arg(expectedSlave)
                .arg(slave));
    }
    const int function = static_cast<unsigned char>(payload.at(1));
    if (function & 0x80) {
        if (payload.size() != 3) {
            throw ModbusProtocolError(QStringLiteral("异常响应长度错误"));
        }
        throw ModbusExceptionResponse(
            slave, function & 0x7F, static_cast<unsigned char>(payload.at(2)));
    }
    return payload;
}

QVector<quint16> parseRegisterResponse(const QByteArray &data,
                                       int count,
                                       int expectedSlave,
                                       int expectedFunction)
{
    const QByteArray payload = parseException(data, expectedSlave);
    if (static_cast<unsigned char>(payload.at(1)) != expectedFunction) {
        throw ModbusProtocolError(QStringLiteral("功能码不匹配"));
    }
    if (payload.size() < 3) {
        throw ModbusProtocolError(QStringLiteral("寄存器响应长度不足"));
    }
    const int expectedBytes = count * 2;
    if (static_cast<unsigned char>(payload.at(2)) != expectedBytes) {
        throw ModbusProtocolError(QStringLiteral("寄存器字节数错误"));
    }
    if (payload.size() != 3 + expectedBytes) {
        throw ModbusProtocolError(QStringLiteral("寄存器响应总长度错误"));
    }
    QVector<quint16> result;
    result.reserve(count);
    for (int index = 0; index < count; ++index) {
        result.append(static_cast<quint16>(readU16(payload, 3 + index * 2)));
    }
    return result;
}

QVector<bool> parseBitResponse(const QByteArray &data,
                               int count,
                               int expectedSlave,
                               int expectedFunction)
{
    const QByteArray payload = parseException(data, expectedSlave);
    if (expectedFunction >= 0
        && static_cast<unsigned char>(payload.at(1)) != expectedFunction) {
        throw ModbusProtocolError(QStringLiteral("功能码不匹配"));
    }
    if (payload.size() < 3) {
        throw ModbusProtocolError(QStringLiteral("位响应长度不足"));
    }
    const int expectedBytes = (count + 7) / 8;
    if (static_cast<unsigned char>(payload.at(2)) != expectedBytes) {
        throw ModbusProtocolError(QStringLiteral("位数据字节数错误"));
    }
    if (payload.size() != 3 + expectedBytes) {
        throw ModbusProtocolError(QStringLiteral("位响应总长度错误"));
    }
    QVector<bool> result;
    result.reserve(count);
    for (int index = 0; index < count; ++index) {
        const auto byte = static_cast<unsigned char>(payload.at(3 + index / 8));
        result.append((byte & (1 << (index % 8))) != 0);
    }
    return result;
}

bool parseWriteSingleCoilResponse(const QByteArray &request,
                                  const QByteArray &response,
                                  int expectedSlave)
{
    checkFrame(response);
    const QByteArray payload = parseException(response, expectedSlave);
    if (payload.size() != 6
        || static_cast<unsigned char>(payload.at(1)) != 5) {
        throw ModbusProtocolError(QStringLiteral("写单线圈确认帧格式错误"));
    }
    if (response.first(response.size() - 2) != request.first(request.size() - 2)) {
        throw ModbusProtocolError(QStringLiteral("写单线圈确认帧与请求不一致"));
    }
    return true;
}

int responseLengthFromHead(const QByteArray &head, const QByteArray &request)
{
    if (head.size() < 2) {
        return 3;
    }
    const int function = static_cast<unsigned char>(head.at(1));
    if (function & 0x80) {
        return 5;
    }
    if (function >= 1 && function <= 4) {
        if (head.size() < 3) {
            return -1;
        }
        return 5 + static_cast<unsigned char>(head.at(2));
    }
    if (function == 5 || function == 6 || function == 15 || function == 16) {
        return 8;
    }
    if (!request.isEmpty()) {
        throw ModbusProtocolError(
            QStringLiteral("不支持的响应功能码 %1").arg(function));
    }
    return -1;
}

SimulatorSerial::SimulatorSerial(int slave)
    : m_slave(std::clamp(slave, 1, 247))
{
    m_clock.start();
}

void SimulatorSerial::resetInputBuffer()
{
    m_rx.clear();
}

qint64 SimulatorSerial::write(const QByteArray &request)
{
    handleRequest(request);
    return request.size();
}

QByteArray SimulatorSerial::read(int maxSize)
{
    const QByteArray result = m_rx.left(maxSize);
    m_rx.remove(0, result.size());
    return result;
}

void SimulatorSerial::close()
{
    m_open = false;
    m_rx.clear();
}

QByteArray SimulatorSerial::exceptionFrame(int function, int code) const
{
    QByteArray payload;
    payload.append(static_cast<char>(m_slave));
    payload.append(static_cast<char>(function | 0x80));
    payload.append(static_cast<char>(code));
    return frame(payload);
}

void SimulatorSerial::handleRequest(const QByteArray &request)
{
    m_rx.clear();
    QByteArray payload;
    try {
        payload = checkFrame(request);
    } catch (const ModbusError &) {
        return;
    }
    if (payload.size() < 4
        || static_cast<unsigned char>(payload.at(0)) != m_slave) {
        return;
    }

    const int function = static_cast<unsigned char>(payload.at(1));
    if (function >= 1 && function <= 4) {
        if (payload.size() != 6) {
            m_rx.append(exceptionFrame(function, 3));
            return;
        }
        const int address = readU16(payload, 2);
        const int count = readU16(payload, 4);
        if (count < 1 || count > 125) {
            m_rx.append(exceptionFrame(function, 3));
            return;
        }
        if (function == 1 || function == 2) {
            const QVector<bool> values = readBits(address, count, function);
            const int byteCount = (count + 7) / 8;
            QByteArray data(byteCount, '\0');
            for (int index = 0; index < values.size(); ++index) {
                if (values.at(index)) {
                    data[index / 8] = static_cast<char>(
                        static_cast<unsigned char>(data.at(index / 8))
                        | (1 << (index % 8)));
                }
            }
            QByteArray body;
            body.append(static_cast<char>(m_slave));
            body.append(static_cast<char>(function));
            body.append(static_cast<char>(byteCount));
            body.append(data);
            m_rx.append(frame(body));
        } else {
            const QVector<quint16> values = readRegisters(address, count);
            QByteArray body;
            body.append(static_cast<char>(m_slave));
            body.append(static_cast<char>(function));
            body.append(static_cast<char>(count * 2));
            for (quint16 value : values) {
                appendU16(body, value);
            }
            m_rx.append(frame(body));
        }
        return;
    }

    if (function == 5) {
        if (payload.size() != 6) {
            m_rx.append(exceptionFrame(function, 3));
            return;
        }
        const int address = readU16(payload, 2);
        const int value = readU16(payload, 4);
        if (value != 0 && value != 0xFF00) {
            m_rx.append(exceptionFrame(function, 3));
            return;
        }
        if (address >= 0 && address < m_coils.size()) {
            m_coils[address] = value == 0xFF00;
            m_rx.append(frame(payload));
        } else {
            m_rx.append(exceptionFrame(function, 2));
        }
        return;
    }
    m_rx.append(exceptionFrame(function, 1));
}

QVector<bool> SimulatorSerial::readBits(int address, int count, int function) const
{
    QVector<bool> result;
    result.reserve(count);
    if (function == 1) {
        for (int index = address; index < address + count; ++index) {
            result.append(index >= 0 && index < m_coils.size()
                              ? m_coils.at(index) : false);
        }
        return result;
    }
    const qint64 elapsedMs = m_clock.elapsed();
    const int elapsedSeconds = static_cast<int>(elapsedMs / 1000);
    for (int index = address; index < address + count; ++index) {
        if (index >= 12 && index < 24) {
            const int channel = index - 12;
            result.append((channel * 7 + elapsedSeconds / 2) % 3 == 0);
        } else if (index < 5) {
            result.append(m_coils.at(12 + index));
        } else if (index < 10) {
            result.append(((index - 5) * 7 + elapsedSeconds / 2) % 3 == 0);
        } else {
            result.append(false);
        }
    }
    return result;
}

QVector<quint16> SimulatorSerial::readRegisters(int address, int count)
{
    if (address < 0 || address + count > 64) {
        throw ModbusExceptionResponse(m_slave, 4, 2);
    }
    ++m_readCount;
    const double seconds = m_clock.elapsed() / 1000.0;
    QVector<quint16> registers(64, 0);
    for (int index = 0; index < 20; ++index) {
        const int channel = index / 5;
        const int sample = index % 5;
        const int baseline = 220 + channel * 150;
        const int wave = static_cast<int>(140.0 * std::sin(seconds / 3.0 + channel * 0.8));
        const int ripple = sample * 3 + (m_readCount % 4);
        registers[index] = static_cast<quint16>(
            std::clamp(baseline + wave + ripple, 0, 1023));
    }
    registers[20] = 0x0055;
    registers[21] = 1;

    QVector<quint16> result;
    result.reserve(count);
    for (int index = address; index < address + count; ++index) {
        result.append(index >= 0 && index < registers.size()
                          ? registers.at(index) : 0);
    }
    return result;
}

} // namespace monitor

#pragma once

#include <QByteArray>
#include <QElapsedTimer>
#include <QString>
#include <QVector>

#include <stdexcept>

#include "core/serialchannel.h"

namespace monitor {

class ModbusError : public std::runtime_error {
public:
    explicit ModbusError(const QString &message)
        : std::runtime_error(message.toStdString())
        , m_message(message)
    {
    }

    const QString &message() const { return m_message; }

private:
    QString m_message;
};

class ModbusProtocolError : public ModbusError {
public:
    using ModbusError::ModbusError;
};

class ModbusExceptionResponse : public ModbusError {
public:
    ModbusExceptionResponse(int slave, int function, int code)
        : ModbusError(QStringLiteral("Modbus 异常：从站 %1，功能码 %2，异常码 %3")
                          .arg(slave)
                          .arg(function)
                          .arg(code))
        , slave(slave)
        , function(function)
        , code(code)
    {
    }

    int slave;
    int function;
    int code;
};

quint16 crc16(const QByteArray &data);
QByteArray frame(const QByteArray &payload);
QByteArray checkFrame(const QByteArray &data);
QByteArray readBits(int slave, int function, int address, int count);
QByteArray readHoldingRegisters(int slave, int address, int count);
QByteArray readInputRegisters(int slave, int address, int count);
QByteArray readDiscreteInputs(int slave, int address, int count);
QByteArray readCoils(int slave, int address, int count);
QByteArray writeSingleCoil(int slave, int address, bool on);
QByteArray parseException(const QByteArray &data,
                          int expectedSlave = -1);
QVector<quint16> parseRegisterResponse(const QByteArray &data,
                                       int count,
                                       int expectedSlave = -1,
                                       int expectedFunction = 3);
QVector<bool> parseBitResponse(const QByteArray &data,
                               int count,
                               int expectedSlave = -1,
                               int expectedFunction = -1);
bool parseWriteSingleCoilResponse(const QByteArray &request,
                                  const QByteArray &response,
                                  int expectedSlave = -1);
int responseLengthFromHead(const QByteArray &head,
                           const QByteArray &request = {});

// The in-memory slave mirrors the existing demo mode, without external hardware.
class SimulatorSerial final : public ISerialChannel {
public:
    explicit SimulatorSerial(int slave = 1);

    void resetInputBuffer();
    qint64 write(const QByteArray &request);
    QByteArray read(int maxSize);
    void close();
    bool isOpen() const { return m_open; }
    int slave() const { return m_slave; }

private:
    QByteArray exceptionFrame(int function, int code) const;
    void handleRequest(const QByteArray &request);
    QVector<bool> readBits(int address, int count, int function) const;
    QVector<quint16> readRegisters(int address, int count);

    int m_slave = 1;
    bool m_open = true;
    QByteArray m_rx;
    QVector<bool> m_coils = QVector<bool>(64, false);
    QElapsedTimer m_clock;
    int m_readCount = 0;
};

} // namespace monitor

#include "core/serialchannel.h"

#include "core/modbusrtu.h"
#include "core/settings.h"

#include <QThread>

#if defined(Q_OS_WIN)
#include <windows.h>
#endif

#if !defined(Q_OS_WIN) && defined(MODBUS_HAS_QT_SERIALPORT)
#include <QSerialPort>
#include <QSerialPortInfo>
#endif

namespace monitor {

namespace {

#if defined(Q_OS_WIN)

QString portSystemName(const QString &port)
{
    return port.startsWith(QStringLiteral("\\\\.\\"))
        ? port : QStringLiteral("\\\\.\\") + port;
}

class WinSerialChannel final : public ISerialChannel {
public:
    explicit WinSerialChannel(const Settings &settings)
    {
        const std::wstring path = portSystemName(settings.port).toStdWString();
        m_handle = CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE,
                               0, nullptr, OPEN_EXISTING, 0, nullptr);
        if (m_handle == INVALID_HANDLE_VALUE) {
            throw ModbusError(
                QStringLiteral("无法打开 %1（系统错误 %2）")
                    .arg(settings.port).arg(GetLastError()));
        }
        DCB state{};
        state.DCBlength = sizeof(state);
        if (!GetCommState(m_handle, &state)) {
            close();
            throw ModbusError(QStringLiteral("读取串口参数失败"));
        }
        state.BaudRate = settings.baudrate;
        state.ByteSize = static_cast<BYTE>(settings.bytesize);
        state.Parity = settings.parity == QStringLiteral("E") ? EVENPARITY
            : settings.parity == QStringLiteral("O") ? ODDPARITY
                                                     : NOPARITY;
        state.fParity = settings.parity != QStringLiteral("N");
        state.StopBits = settings.stopbits == 2.0 ? TWOSTOPBITS
            : settings.stopbits == 1.5 ? ONE5STOPBITS
                                       : ONESTOPBIT;
        state.fBinary = TRUE;
        state.fDtrControl = DTR_CONTROL_ENABLE;
        // The onboard CH340K uses RTS# for MCU reset during ISP.
        state.fRtsControl = RTS_CONTROL_DISABLE;
        state.fOutxCtsFlow = FALSE;
        state.fOutxDsrFlow = FALSE;
        state.fOutX = FALSE;
        state.fInX = FALSE;
        // 不要让任何单个读写错误把整个端口通信置为中止状态。
        state.fAbortOnError = FALSE;
        if (!SetCommState(m_handle, &state)) {
            close();
            throw ModbusError(QStringLiteral("设置串口参数失败"));
        }
        COMMTIMEOUTS timeouts{};
        timeouts.ReadIntervalTimeout = MAXDWORD;
        timeouts.WriteTotalTimeoutConstant = settings.timeoutMs;
        if (!SetCommTimeouts(m_handle, &timeouts)) {
            close();
            throw ModbusError(QStringLiteral("设置串口超时失败"));
        }
        SetupComm(m_handle, 4096, 4096);
        PurgeComm(m_handle, PURGE_RXCLEAR | PURGE_TXCLEAR
                                | PURGE_RXABORT | PURGE_TXABORT);
    }

    ~WinSerialChannel() override { close(); }

    void resetInputBuffer() override
    {
        if (m_handle != INVALID_HANDLE_VALUE) {
            PurgeComm(m_handle, PURGE_RXCLEAR | PURGE_RXABORT);
        }
    }

    qint64 write(const QByteArray &request) override
    {
        if (m_handle == INVALID_HANDLE_VALUE) {
            return -1;
        }
        // 串口可能短写（只写出一部分字节），循环续写直到全部写完。
        qint64 total = 0;
        while (total < request.size()) {
            DWORD written = 0;
            const DWORD chunk = static_cast<DWORD>(request.size() - total);
            if (!WriteFile(m_handle, request.constData() + total, chunk,
                           &written, nullptr)) {
                return -1;
            }
            if (written == 0) {
                // 超时等原因导致本次一个字节都没写出去：直接判失败，
                // 避免无限循环；调用方会按“写入不完整”处理。
                return -1;
            }
            total += static_cast<qint64>(written);
        }
        return total;
    }

    QByteArray read(int maxSize) override
    {
        if (maxSize <= 0) {
            return {};
        }
        QByteArray result(maxSize, '\0');
        DWORD received = 0;
        if (!ReadFile(m_handle, result.data(), static_cast<DWORD>(maxSize),
                      &received, nullptr)) {
            // 硬失败（句柄失效、设备被拔出等）不能伪装成“暂时无数据”，
            // 必须带上 GetLastError() 抛给上层，由上层按通信失败处理。
            throw ModbusError(QStringLiteral("串口读取失败（系统错误 %1）")
                                  .arg(GetLastError()));
        }
        if (received == 0) {
            // 非阻塞轮询语义：暂时没有数据，返回空数组。
            return {};
        }
        result.resize(static_cast<int>(received));
        return result;
    }

    void close() override
    {
        if (m_handle != INVALID_HANDLE_VALUE) {
            CloseHandle(m_handle);
            m_handle = INVALID_HANDLE_VALUE;
        }
    }

private:
    HANDLE m_handle = INVALID_HANDLE_VALUE;
};

// 探测用句柄的 RAII 包装：任何返回路径（含异常展开）都会关闭句柄，
// 避免枚举端口时泄漏。
class ScopedHandle {
public:
    explicit ScopedHandle(HANDLE handle) : m_handle(handle) {}
    ~ScopedHandle() { release(); }
    ScopedHandle(const ScopedHandle &) = delete;
    ScopedHandle &operator=(const ScopedHandle &) = delete;

    bool isValid() const { return m_handle != INVALID_HANDLE_VALUE; }
    void release()
    {
        if (m_handle != INVALID_HANDLE_VALUE) {
            CloseHandle(m_handle);
            m_handle = INVALID_HANDLE_VALUE;
        }
    }

private:
    HANDLE m_handle = INVALID_HANDLE_VALUE;
};

// 注意：本函数会逐个打开 COM1..COM256 做探测（端口被占用或不存在时
// CreateFileW 直接失败），可能阻塞几十到几百毫秒。请在非 GUI 线程调用，
// 不要在主线程里同步枚举端口。
QStringList winPorts()
{
    QStringList result;
    for (int index = 1; index <= 256; ++index) {
        try {
            const QString name = QStringLiteral("COM%1").arg(index);
            const std::wstring path = portSystemName(name).toStdWString();
            ScopedHandle handle(CreateFileW(path.c_str(),
                                            GENERIC_READ | GENERIC_WRITE, 0,
                                            nullptr, OPEN_EXISTING, 0,
                                            nullptr));
            if (!handle.isValid()) {
                continue;
            }
            // 探测完成立即释放句柄，不要在 append 期间继续持有。
            handle.release();
            result.append(name);
        } catch (...) {
            // 单个端口探测失败（例如内存不足）不应中断整体枚举，
            // 也不允许异常逃逸到调用方。
            continue;
        }
    }
    return result;
}

#elif defined(MODBUS_HAS_QT_SERIALPORT)

class PosixSerialChannel final : public ISerialChannel {
public:
    explicit PosixSerialChannel(const Settings &settings)
    {
        m_port.setPortName(settings.port);
        m_port.setBaudRate(settings.baudrate);
        m_port.setDataBits(static_cast<QSerialPort::DataBits>(settings.bytesize));
        m_port.setParity(settings.parity == QStringLiteral("E")
            ? QSerialPort::EvenParity
            : settings.parity == QStringLiteral("O")
                ? QSerialPort::OddParity : QSerialPort::NoParity);
        m_port.setStopBits(settings.stopbits == 2.0 ? QSerialPort::TwoStop
            : settings.stopbits == 1.5 ? QSerialPort::OneAndHalfStop
                                       : QSerialPort::OneStop);
        if (!m_port.open(QIODevice::ReadWrite)) {
            throw ModbusError(
                QStringLiteral("无法打开 %1：%2")
                    .arg(settings.port, m_port.errorString()));
        }
    }
    void resetInputBuffer() override { m_port.clear(QSerialPort::Input); }
    qint64 write(const QByteArray &request) override
    {
        return m_port.write(request);
    }
    QByteArray read(int maxSize) override { return m_port.read(maxSize); }
    void close() override { m_port.close(); }

private:
    QSerialPort m_port;
};

#else
#error "Qt SerialPort is required on non-Windows builds"
#endif

} // namespace

std::unique_ptr<ISerialChannel> openSerialChannel(const Settings &settings)
{
#if defined(Q_OS_WIN)
    return std::make_unique<WinSerialChannel>(settings);
#elif defined(MODBUS_HAS_QT_SERIALPORT)
    return std::make_unique<PosixSerialChannel>(settings);
#else
#error "Qt SerialPort is required on non-Windows builds"
#endif
}

QStringList availableSerialPorts()
{
#if defined(Q_OS_WIN)
    return winPorts();
#else
    QStringList result;
    for (const QSerialPortInfo &info : QSerialPortInfo::availablePorts()) {
        result.append(info.portName());
    }
    return result;
#endif
}

} // namespace monitor

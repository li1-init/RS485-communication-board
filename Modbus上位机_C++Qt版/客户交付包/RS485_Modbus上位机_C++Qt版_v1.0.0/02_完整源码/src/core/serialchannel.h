#pragma once

#include <QByteArray>
#include <QStringList>

#include <memory>

namespace monitor {

struct Settings;

class ISerialChannel {
public:
    virtual ~ISerialChannel() = default;
    virtual void resetInputBuffer() = 0;
    virtual qint64 write(const QByteArray &request) = 0;
    virtual QByteArray read(int maxSize) = 0;
    virtual void close() = 0;
};

std::unique_ptr<ISerialChannel> openSerialChannel(const Settings &settings);
QStringList availableSerialPorts();

} // namespace monitor

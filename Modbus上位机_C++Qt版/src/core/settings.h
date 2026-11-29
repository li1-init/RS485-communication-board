#pragma once

#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <QVector>

namespace monitor {

struct Settings {
    int configVersion = 3;
    QString port;
    int slave = 1;
    int baudrate = 9600;
    int bytesize = 8;
    QString parity = QStringLiteral("N");
    double stopbits = 1.0;
    int timeoutMs = 500;
    int retryCount = 2;
    int offlineAfter = 3;
    int pollMs = 2000;
    int turnaroundMs = 20;
    QVector<int> reconnectDelaysMs{2000, 5000, 10000};

    int adcFunction = 4;
    int adcAddress = 0;
    int adcChannelCount = 4;
    int adcSamplesPerChannel = 5;
    bool adcStatusRegister = true;
    double adcScale = 5.0 / 1023.0;
    int adcMin = 0;
    int adcMax = 1023;

    int inputAddress = 12;
    int inputCount = 12;
    int outputAddress = 0;
    int outputCount = 12;
    int commandAddress = 12;
    int commandCount = 5;
    int directOutputAddress = 0;
    int directOutputCount = 4;

    bool safeOutputsOnConnect = true;
    bool controlOnlyMode = true;
    bool autoRulesEnabled = true;
    bool diagnosticFrames = false;

    QStringList inputNames;
    QStringList outputNames;
    QStringList commandNames;

    static Settings defaults();
    static Settings fromJson(const QJsonObject &object);
    QJsonObject toJson() const;
    QString deviceId() const;

    bool operator==(const Settings &other) const;
};

// 只有串口线路参数（端口/波特率/数据位/校验/停止位）变化才需要重新打开串口；
// 其余参数（轮询间隔、地址、名称、通道数等）可以在线生效，不必关闭输出再重连。
bool requiresSerialReopen(const Settings &before, const Settings &after);

class SettingsStore {
public:
    explicit SettingsStore(QString userDataDirectory = {});

    QString dataDirectory() const;
    QString configPath() const;
    // warning 非空时返回“配置文件损坏已回退默认值”的说明（原文件会被备份为 .bad）。
    Settings load(QString *warning = nullptr) const;
    bool save(const Settings &settings, QString *error = nullptr) const;

    static QString defaultDataDirectory();

private:
    QString m_dataDirectory;
};

} // namespace monitor

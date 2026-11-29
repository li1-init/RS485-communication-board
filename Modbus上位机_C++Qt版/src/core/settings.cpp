#include "core/settings.h"

#include <QDir>
#include <QCoreApplication>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>
#include <QStandardPaths>

#include <algorithm>

namespace monitor {

namespace {

const QStringList kInputNames{
    QStringLiteral("隔离输入 1"), QStringLiteral("隔离输入 2"),
    QStringLiteral("隔离输入 3"), QStringLiteral("隔离输入 4"),
    QStringLiteral("隔离输入 5"), QStringLiteral("隔离输入 6"),
    QStringLiteral("隔离输入 7"), QStringLiteral("隔离输入 8"),
    QStringLiteral("隔离输入 9"), QStringLiteral("隔离输入 10"),
    QStringLiteral("隔离输入 11"), QStringLiteral("隔离输入 12"),
};

const QStringList kOutputNames{
    QStringLiteral("上位机控制"), QStringLiteral("上位机控制"),
    QStringLiteral("上位机控制"), QStringLiteral("上位机控制"),
    QStringLiteral("升降"), QStringLiteral("罩合拢"),
    QStringLiteral("喷漆"), QStringLiteral("吸气"),
    QStringLiteral("其他功能"), QStringLiteral("其他功能"),
    QStringLiteral("其他功能"), QStringLiteral("其他功能"),
};

const QStringList kCommandNames{
    QStringLiteral("命令 1"), QStringLiteral("命令 2"),
    QStringLiteral("命令 3"), QStringLiteral("命令 4"),
    QStringLiteral("命令 5"),
};

QStringList completeNames(const QStringList &names, const QStringList &fallback)
{
    QStringList result = names;
    for (int i = 0; i < fallback.size(); ++i) {
        if (i >= result.size() || result.at(i).trimmed().isEmpty()) {
            if (i < result.size()) {
                result[i] = fallback.at(i);
            } else {
                result.append(fallback.at(i));
            }
        }
    }
    return result;
}

QVector<int> parseDelays(const QJsonValue &value)
{
    QVector<int> result;
    if (value.isArray()) {
        for (const auto &entry : value.toArray()) {
            const int delay = entry.toInt();
            if (delay >= 100) {
                result.append(delay);
            }
        }
    }
    if (result.isEmpty()) {
        result = {2000, 5000, 10000};
    }
    return result;
}

bool copyFileIfExists(const QString &source, const QString &target)
{
    if (!QFileInfo::exists(source) || QFileInfo::exists(target)) {
        return true;
    }
    return QFile::copy(source, target);
}

} // namespace

Settings Settings::defaults()
{
    Settings s;
    s.inputNames = kInputNames;
    s.outputNames = kOutputNames;
    s.commandNames = kCommandNames;
    return s;
}

Settings Settings::fromJson(const QJsonObject &object)
{
    Settings s = defaults();

    auto readInt = [&object](const char *key, int fallback, int minValue, int maxValue) {
        const int value = object.value(QLatin1String(key)).toInt(fallback);
        return std::clamp(value, minValue, maxValue);
    };

    const int sourceVersion = object.value(QStringLiteral("config_version"))
                                  .toInt(s.configVersion);
    s.configVersion = readInt("config_version", s.configVersion, 0, 100);
    s.port = object.value(QStringLiteral("port")).toString(s.port);
    s.slave = readInt("slave", s.slave, 1, 247);
    s.baudrate = readInt("baudrate", s.baudrate, 300, 4000000);
    s.bytesize = readInt("bytesize", s.bytesize, 5, 8);
    const QString parity = object.value(QStringLiteral("parity")).toString(s.parity).toUpper();
    s.parity = (parity == QStringLiteral("E") || parity == QStringLiteral("O"))
        ? parity : QStringLiteral("N");
    const double stopbits = object.value(QStringLiteral("stopbits")).toDouble(s.stopbits);
    s.stopbits = (stopbits == 1.5 || stopbits == 2.0) ? stopbits : 1.0;
    s.timeoutMs = readInt("timeout_ms", s.timeoutMs, 50, 60000);
    s.retryCount = readInt("retry_count", s.retryCount, 0, 10);
    s.offlineAfter = readInt("offline_after", s.offlineAfter, 1, 100);
    s.pollMs = readInt("poll_ms", s.pollMs, 100, 86400000);
    s.turnaroundMs = readInt("turnaround_ms", s.turnaroundMs, 0, 10000);
    s.reconnectDelaysMs = parseDelays(object.value(QStringLiteral("reconnect_delays_ms")));

    s.adcFunction = readInt("adc_function", s.adcFunction, 3, 4);
    s.adcAddress = readInt("adc_address", s.adcAddress, 0, 65535);
    s.adcChannelCount = readInt("adc_channel_count", s.adcChannelCount, 1, 4);
    s.adcSamplesPerChannel = readInt(
        "adc_samples_per_channel", s.adcSamplesPerChannel, 1, 32);
    s.adcStatusRegister = object.value(QStringLiteral("adc_status_register"))
                              .toBool(s.adcStatusRegister);
    const int maxAdcRegisters = 125 - (s.adcStatusRegister ? 1 : 0);
    s.adcSamplesPerChannel = std::clamp(
        s.adcSamplesPerChannel, 1,
        std::max(1, maxAdcRegisters / std::max(1, s.adcChannelCount)));
    const double scale = object.value(QStringLiteral("adc_scale")).toDouble(s.adcScale);
    s.adcScale = scale > 0.0 ? scale : s.adcScale;
    s.adcMin = readInt("adc_min", s.adcMin, -1000000, 1000000);
    s.adcMax = readInt("adc_max", s.adcMax, -1000000, 1000000);
    if (s.adcMin > s.adcMax) {
        std::swap(s.adcMin, s.adcMax);
    }

    s.inputAddress = readInt("input_address", s.inputAddress, 0, 65535);
    s.inputCount = readInt("input_count", s.inputCount, 1, 12);
    s.outputAddress = readInt("output_address", s.outputAddress, 0, 65535);
    s.outputCount = readInt("output_count", s.outputCount, 1, 12);
    s.commandAddress = readInt("command_address", s.commandAddress, 0, 65535);
    s.commandCount = readInt("command_count", s.commandCount, 1, 5);
    s.directOutputAddress = 0; /* 本阶段固定控制 Modbus 线圈 OUT0～OUT3。 */
    s.directOutputCount = 4; /* UI 开关与 MCU 可写线圈数保持一致。 */

    // v2 的默认映射把命令状态与物理输入混在 FC02 0～11。
    // v3 使用固件的扩展映射：物理输入 IN1～IN12 位于 FC02 12～23，
    // 5 路命令状态继续由 FC01 12～16 单独读取。
    if (sourceVersion < 3 && s.inputAddress == 0) {
        s.inputAddress = 12;
        s.inputNames = kInputNames;
        s.configVersion = 3;
    }

    const int adcStatusCount = s.adcStatusRegister ? 1 : 0;
    const int minimumAdcRegisters = s.adcChannelCount + adcStatusCount;
    s.adcAddress = std::min(s.adcAddress, 0x10000 - minimumAdcRegisters);
    const int availableAdcRegisters =
        0x10000 - s.adcAddress - adcStatusCount;
    s.adcSamplesPerChannel = std::min(
        s.adcSamplesPerChannel,
        std::max(1, availableAdcRegisters / s.adcChannelCount));

    const auto clampRange = [](int &address, int &count) {
        address = std::clamp(address, 0, 0xFFFF);
        count = std::clamp(count, 1, 0x10000 - address);
    };
    clampRange(s.inputAddress, s.inputCount);
    clampRange(s.outputAddress, s.outputCount);
    clampRange(s.commandAddress, s.commandCount);
    clampRange(s.directOutputAddress, s.directOutputCount);

    s.safeOutputsOnConnect = object.value(QStringLiteral("safe_outputs_on_connect"))
                                 .toBool(s.safeOutputsOnConnect);
    s.controlOnlyMode = object.value(QStringLiteral("control_only_mode"))
                            .toBool(s.controlOnlyMode);
    s.autoRulesEnabled = object.value(QStringLiteral("auto_rules_enabled"))
                             .toBool(s.autoRulesEnabled);
    s.diagnosticFrames = object.value(QStringLiteral("diagnostic_frames"))
                             .toBool(s.diagnosticFrames);

    auto readNames = [&object](const char *key) {
        QStringList names;
        const QJsonArray array = object.value(QLatin1String(key)).toArray();
        for (const QJsonValue &value : array) {
            names.append(value.toString());
        }
        return names;
    };
    s.inputNames = completeNames(readNames("input_names"), kInputNames);
    s.outputNames = completeNames(readNames("output_names"), kOutputNames);
    s.commandNames = completeNames(readNames("command_names"), kCommandNames);
    return s;
}

QJsonObject Settings::toJson() const
{
    QJsonArray delays;
    for (int value : reconnectDelaysMs) {
        delays.append(value);
    }
    auto namesArray = [](const QStringList &names) {
        QJsonArray result;
        for (const QString &name : names) {
            result.append(name);
        }
        return result;
    };

    return {
        {QStringLiteral("config_version"), configVersion},
        {QStringLiteral("port"), port},
        {QStringLiteral("slave"), slave},
        {QStringLiteral("baudrate"), baudrate},
        {QStringLiteral("bytesize"), bytesize},
        {QStringLiteral("parity"), parity},
        {QStringLiteral("stopbits"), stopbits},
        {QStringLiteral("timeout_ms"), timeoutMs},
        {QStringLiteral("retry_count"), retryCount},
        {QStringLiteral("offline_after"), offlineAfter},
        {QStringLiteral("poll_ms"), pollMs},
        {QStringLiteral("turnaround_ms"), turnaroundMs},
        {QStringLiteral("reconnect_delays_ms"), delays},
        {QStringLiteral("adc_function"), adcFunction},
        {QStringLiteral("adc_address"), adcAddress},
        {QStringLiteral("adc_channel_count"), adcChannelCount},
        {QStringLiteral("adc_samples_per_channel"), adcSamplesPerChannel},
        {QStringLiteral("adc_status_register"), adcStatusRegister},
        {QStringLiteral("adc_scale"), adcScale},
        {QStringLiteral("adc_min"), adcMin},
        {QStringLiteral("adc_max"), adcMax},
        {QStringLiteral("input_address"), inputAddress},
        {QStringLiteral("input_count"), inputCount},
        {QStringLiteral("output_address"), outputAddress},
        {QStringLiteral("output_count"), outputCount},
        {QStringLiteral("command_address"), commandAddress},
        {QStringLiteral("command_count"), commandCount},
        {QStringLiteral("direct_output_address"), directOutputAddress},
        {QStringLiteral("direct_output_count"), directOutputCount},
        {QStringLiteral("safe_outputs_on_connect"), safeOutputsOnConnect},
        {QStringLiteral("control_only_mode"), controlOnlyMode},
        {QStringLiteral("auto_rules_enabled"), autoRulesEnabled},
        {QStringLiteral("diagnostic_frames"), diagnosticFrames},
        {QStringLiteral("input_names"), namesArray(inputNames)},
        {QStringLiteral("output_names"), namesArray(outputNames)},
        {QStringLiteral("command_names"), namesArray(commandNames)},
    };
}

QString Settings::deviceId() const
{
    return QStringLiteral("%1/%2").arg(port.isEmpty() ? QStringLiteral("unknown") : port)
        .arg(slave);
}

bool Settings::operator==(const Settings &other) const
{
    return toJson() == other.toJson();
}

SettingsStore::SettingsStore(QString userDataDirectory)
    : m_dataDirectory(QDir::cleanPath(userDataDirectory.isEmpty()
              ? defaultDataDirectory()
              : userDataDirectory))
{
}

QString SettingsStore::dataDirectory() const
{
    return m_dataDirectory;
}

QString SettingsStore::configPath() const
{
    return QDir(m_dataDirectory).filePath(QStringLiteral("config.json"));
}

Settings SettingsStore::load(QString *warning) const
{
    if (warning) {
        warning->clear();
    }
    Settings result = Settings::defaults();

    QFile bundled(QStringLiteral(":/config.default.json"));
    if (bundled.open(QIODevice::ReadOnly)) {
        const QJsonDocument document = QJsonDocument::fromJson(bundled.readAll());
        if (document.isObject()) {
            result = Settings::fromJson(document.object());
        }
    }

    QFile user(configPath());
    if (!user.exists()) {
        return result;
    }
    if (!user.open(QIODevice::ReadOnly)) {
        if (warning) {
            *warning = QStringLiteral("无法读取配置文件 %1：%2，已使用默认参数")
                           .arg(configPath(), user.errorString());
        }
        return result;
    }
    const QByteArray raw = user.readAll();
    user.close();

    QJsonParseError parseError{};
    const QJsonDocument document = QJsonDocument::fromJson(raw, &parseError);
    QString problem;
    if (parseError.error != QJsonParseError::NoError) {
        problem = QStringLiteral("%1（偏移 %2）")
                      .arg(parseError.errorString())
                      .arg(parseError.offset);
    } else if (!document.isObject()) {
        problem = QStringLiteral("内容不是 JSON 对象");
    }
    if (!problem.isEmpty()) {
        // 绝不静默丢弃用户配置：先备份原文件，再回退默认值，
        // 否则下一次“保存设置”会把损坏前的内容彻底覆盖。
        const QString backupPath = configPath() + QStringLiteral(".bad");
        QFile::remove(backupPath);
        const bool backedUp = QFile::rename(configPath(), backupPath);
        if (warning) {
            *warning = backedUp
                ? QStringLiteral("配置文件损坏（%1），已备份为 %2 并回退默认参数")
                      .arg(problem, backupPath)
                : QStringLiteral("配置文件损坏（%1），已回退默认参数（备份失败）")
                      .arg(problem);
        }
        return result;
    }
    result = Settings::fromJson(document.object());
    return result;
}

bool requiresSerialReopen(const Settings &before, const Settings &after)
{
    return before.port != after.port
        || before.baudrate != after.baudrate
        || before.bytesize != after.bytesize
        || before.parity != after.parity
        || before.stopbits != after.stopbits;
}

bool SettingsStore::save(const Settings &settings, QString *error) const
{
    QDir dir;
    if (!dir.mkpath(m_dataDirectory)) {
        if (error) {
            *error = QStringLiteral("无法创建数据目录：%1").arg(m_dataDirectory);
        }
        return false;
    }

    QSaveFile file(configPath());
    if (!file.open(QIODevice::WriteOnly)) {
        if (error) {
            *error = file.errorString();
        }
        return false;
    }
    file.write(QJsonDocument(settings.toJson()).toJson(QJsonDocument::Indented));
    if (!file.commit()) {
        if (error) {
            *error = file.errorString();
        }
        return false;
    }
    return true;
}

QString SettingsStore::defaultDataDirectory()
{
    const QString location = QStandardPaths::writableLocation(
        QStandardPaths::AppLocalDataLocation);
    QString appDir = QCoreApplication::applicationDirPath();

    QDir legacy(appDir);
    const QString root = location.isEmpty()
        ? legacy.filePath(QStringLiteral("ModbusMonitorCpp"))
        : QDir(location).filePath(QStringLiteral("ModbusMonitorCpp"));
    QDir().mkpath(root);

    // Preserve an existing portable/user deployment without trying to write beside EXE.
    copyFileIfExists(legacy.filePath(QStringLiteral("config.json")),
                     QDir(root).filePath(QStringLiteral("config.json")));
    // WAL 模式下最近提交的记录可能还在 -wal 里，必须与主库一起迁移，
    // 否则便携版迁移后会静默丢掉最近的数据。
    for (const QString &name : {QStringLiteral("modbus_monitor.db"),
                                QStringLiteral("modbus_monitor.db-wal"),
                                QStringLiteral("modbus_monitor.db-shm")}) {
        copyFileIfExists(legacy.filePath(name), QDir(root).filePath(name));
    }
    return root;
}

} // namespace monitor

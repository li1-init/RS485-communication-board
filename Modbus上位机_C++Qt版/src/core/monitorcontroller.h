#pragma once

#include "core/modbusrtu.h"
#include "core/serialchannel.h"
#include "core/ruleengine.h"
#include "core/settings.h"
#include "core/storage.h"

#include <QMutex>
#include <QObject>
#include <QTimer>

#include <atomic>
#include <memory>

namespace monitor {

struct ControlAction {
    int address = 0;
    bool state = false;
    QString name;
};

class MonitorController : public QObject {
    Q_OBJECT

public:
    explicit MonitorController(QObject *parent = nullptr);
    ~MonitorController() override;

    // Thread-safe: enqueue commands; actual work happens on the worker thread.
    void connectDevice(const Settings &settings);
    void disconnectDevice();
    void updateSettings(const Settings &settings);
    // 只影响本地行为的参数（轮询间隔、阈值、名称、通道配置等）在线生效：
    // 不做安全关闭、不重开串口。
    void updateLocalSettings(const Settings &settings);
    void updateRules(const QVector<Rule> &rules);
    void setAutoRulesEnabled(bool enabled);
    void writeActions(const QVector<ControlAction> &actions,
                      const QString &source = QStringLiteral("人工"));
    void stop();
    bool shutdownSafe() const { return m_shutdownSafe.load(); }

public slots:
    // Must be invoked on the controller's (worker) thread after moveToThread.
    void startPolling();
    // Must be invoked with a blocking queued connection from the GUI thread.
    void shutdownWorker();

signals:
    void statusChanged(const QString &state, const QString &message);
    void sampleReceived(const monitor::Sample &sample);
    void eventOccurred(const monitor::Event &event);
    void rawFrame(const QString &direction, const QByteArray &data);
    void ruleStatesChanged(const QHash<int, monitor::RulePublicState> &states);
    void rulesApplied(bool success);
    void autoRulesApplied(bool enabled);
    void settingsApplied(const monitor::Settings &settings, bool success);
    void commandResult(const QString &source, bool success, const QString &message);

private slots:
    void process();

private:
    struct PendingCommand {
        enum class Type {
            Connect,
            Disconnect,
            Settings,
            LocalSettings,
            Rules,
            AutoRules,
            Write
        };
        Type type = Type::Disconnect;
        Settings settings;
        QVector<Rule> rules;
        QVector<ControlAction> actions;
        QString source;
        bool enabled = false;
    };

    void enqueue(PendingCommand command);
    void handleCommands();
    void tryOpenChannel();
    void pollOnce();
    Sample buildSample(const QVector<quint16> &adcRegisters,
                       const QVector<bool> &inputs,
                       const QVector<bool> &outputs,
                       const QVector<bool> &commands) const;
    QByteArray transact(const QByteArray &request);
    QVector<quint16> readRegistersWithRetries(const QByteArray &request,
                                              const QString &label,
                                              int count,
                                              int function);
    QVector<bool> readBitsWithRetries(const QByteArray &request,
                                     const QString &label,
                                     int count,
                                     int function);
    bool writeOne(int address, bool state, const QString &source);
    void executeActions(const QVector<ControlAction> &actions,
                        const QString &source);
    bool releaseOwnedOutputs(const QString &reason,
                             bool forceOff = false);
    void emitEvent(const QString &category,
                   const QString &level,
                   const QString &message);
    void transition(const QString &state, const QString &message);
    void closeChannel();
    int reconnectDelay(int index) const;
    bool allOff();
    // 退出/断开时的安全关闭总预算：预算用尽后不再逐个输出等待超时。
    int boundedTimeout(int timeoutMs) const;
    // 同类事件限流，避免断线时日志与数据库被刷爆。
    bool shouldReport(const QString &key, qint64 nowMs, int intervalMs);

    std::unique_ptr<ISerialChannel> m_channel;
    QTimer *m_timer = nullptr;
    QMutex m_commandMutex;
    QVector<PendingCommand> m_commands;
    Settings m_settings;
    QVector<Rule> m_rules;
    RuleEngine m_ruleEngine;
    bool m_desired = false;
    bool m_simulatorEnabled = false;
    bool m_safetyReleaseUnconfirmed = false;
    bool m_hasSafetySettings = false;
    Settings m_safetySettings;
    int m_reconnectIndex = 0;
    int m_offlineFailures = 0;
    int m_consecutiveSuccesses = 0;
    qint64 m_nextOpenAt = 0;
    qint64 m_nextPollAt = 0;
    qint64 m_lastNowMs = 0;
    qint64 m_ioDeadline = 0;
    QHash<QString, qint64> m_reportTimes;
    QString m_lastPollError;
    std::atomic<bool> m_abortIo{false};
    std::atomic<bool> m_stopping{false};
    std::atomic<bool> m_shutdownSafe{true};
};

} // namespace monitor

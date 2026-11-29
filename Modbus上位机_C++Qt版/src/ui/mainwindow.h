#pragma once

#include "core/monitorcontroller.h"
#include "core/settings.h"
#include "core/storage.h"
#include "core/storageworker.h"

#include <QMainWindow>
#include <QVector>

class QComboBox;
class QLabel;
class QPushButton;
class QSpinBox;
class QTabWidget;
class QTextEdit;
class QTimer;
class QThread;

namespace ui {

class MonitorPage;
class RulesPage;
class RecordsPage;
class SettingsPage;

class MainWindow : public QMainWindow {
    Q_OBJECT

public:
    explicit MainWindow(QWidget *parent = nullptr);
    ~MainWindow() override;

    void startDemo();
    QString dataDirectory() const;

private:
    void buildUi();
    QWidget *buildTopBar();
    QWidget *buildLogPanel();
    void connectSignals();
    void refreshPorts();
    void applyPortList(const QStringList &ports);
    void toggleConnection();
    void handleStatus(const QString &state, const QString &message);
    void handleSample(const monitor::Sample &sample);
    void handleEvent(const monitor::Event &event);
    void handleRaw(const QString &direction, const QByteArray &data);
    void handleRuleStates(
        const QHash<int, monitor::RulePublicState> &states);
    void handleStorageReady(bool ok, const QString &message);
    void handleStorageProblem(const QString &level, const QString &message);
    void handleRecordsReady(const QVector<monitor::DataRow> &rows,
                            const QVector<monitor::EventRow> &events,
                            const QStringList &devices);
    void handleExportFinished(bool ok,
                              int rows,
                              const QString &path,
                              const QString &error);
    void handleRetentionFinished(int removed,
                                 const QString &warning,
                                 const QString &error);
    void handleCommandResult(const QString &source,
                             bool success,
                             const QString &message);
    void toggleCommand(int index);
    void toggleDirect(int index, bool state);
    void allOff();
    void applyRules(const QVector<monitor::Rule> &rules);
    void applySettings(const monitor::Settings &settings);
    void operationSettings();
    void persistSettings();
    void appendLog(const QString &category,
                   const QString &message,
                   const QString &level = QStringLiteral("info"));
    void clearLog();
    void updateResponseAge();
    void runDataRetention();
    void shutdown();
    void closeEvent(QCloseEvent *event) override;

    monitor::SettingsStore m_settingsStore;
    // 必须声明在 m_settings 之前：m_settings 的初始化会调用
    // m_settingsStore.load(&m_settingsWarning)，此时它必须已经构造完成，
    // 否则写入未构造的对象是未定义行为（实测在非零堆内存下会崩溃）。
    QString m_settingsWarning;
    monitor::Settings m_settings;
    monitor::Settings m_lastAppliedSettings;
    // 最近一次推送给通信模块的参数：用于判断是否需要重开串口。
    // 用“已确认生效”的参数判断会导致“同一份新参数在确认前再点一次保存”
    // 被误判成串口参数变化，从而再次关闭输出并重连。
    monitor::Settings m_lastPushedSettings;
    monitor::Storage m_storage;
    monitor::MonitorController *m_controller = nullptr;
    QThread *m_controllerThread = nullptr;
    monitor::StorageWorker *m_storageWorker = nullptr;
    QThread *m_storageThread = nullptr;
    QTimer *m_ageTimer = nullptr;
    QTimer *m_cleanupTimer = nullptr;
    QVector<monitor::Rule> m_rules;
    QVector<monitor::Rule> m_lastAppliedRules;
    QVector<monitor::Rule> m_pendingRules;
    QVector<bool> m_pendingDirectStates = QVector<bool>(4, false);
    bool m_ruleUpdatePending = false;
    QString m_workerState = QStringLiteral("disconnected");
    bool m_desiredConnected = false;
    bool m_shuttingDown = false;
    bool m_retentionRunning = false;
    bool m_portScanRunning = false;
    bool m_storageReady = false;

    QComboBox *m_port = nullptr;
    QComboBox *m_baud = nullptr;
    QSpinBox *m_slave = nullptr;
    QPushButton *m_connect = nullptr;
    QLabel *m_connectionStatus = nullptr;
    QLabel *m_response = nullptr;
    QTabWidget *m_tabs = nullptr;
    QTextEdit *m_log = nullptr;
    MonitorPage *m_monitorPage = nullptr;
    RulesPage *m_rulesPage = nullptr;
    RecordsPage *m_recordsPage = nullptr;
    SettingsPage *m_settingsPage = nullptr;
};

} // namespace ui

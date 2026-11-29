#include "ui/mainwindow.h"

#include "ui/monitorpage.h"
#include "ui/recordspage.h"
#include "ui/rulespage.h"
#include "ui/settingspage.h"
#include "ui/widgets.h"

#include <QCloseEvent>
#include <QComboBox>
#include <QCoreApplication>
#include <QDateTime>
#include <QEventLoop>
#include <QFile>
#include <QFrame>
#include <QHBoxLayout>
#include <QIntValidator>
#include <QLabel>
#include <QMessageBox>
#include <QMetaObject>
#include <QPushButton>
#include <QScrollBar>
#include <QSpinBox>
#include <QStatusBar>
#include <QSplitter>
#include <QTabWidget>
#include <QTextEdit>
#include <QTimer>
#include <QThread>
#include <QFutureWatcher>
#include <QtConcurrent>
#include <QVBoxLayout>

namespace ui {

namespace {

const QString kSimulatorPort = QStringLiteral("演示模式（无硬件）");

} // namespace

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
    , m_settingsStore()
    // m_settingsWarning 在头文件中声明于 m_settings 之前，因此这里传它的地址
    // 是安全的（成员按声明顺序构造）。注意不要把顺序改回去。
    , m_settings(m_settingsStore.load(&m_settingsWarning))
    , m_storage(m_settingsStore.dataDirectory())
    , m_controller(nullptr)
{
    m_lastAppliedSettings = m_settings;
    m_lastPushedSettings = m_settings;
    setWindowTitle(QStringLiteral("RS485 / Modbus RTU 上位机"));
    resize(1280, 860);
    // 1080p@150% 缩放时可用高度约 672 逻辑像素，最小尺寸必须留出余量，
    // 否则日志面板与状态栏会被挤出屏幕且无法缩小。
    setMinimumSize(900, 560);
    setWindowIcon(QIcon(QStringLiteral(":/modbus.ico")));
    if (!m_storage.isOpen()) {
        QMessageBox::critical(
            this, QStringLiteral("数据存储初始化失败"),
            QStringLiteral("无法打开 SQLite 数据库：\n%1\n\n数据目录：%2")
                .arg(m_storage.errorString(), m_settingsStore.dataDirectory()));
    }
    m_rules = m_storage.listRules();
    m_lastAppliedRules = m_rules;

    // 采集/通信放到独立工作线程，避免真实串口无响应时阻塞界面。
    m_controllerThread = new QThread(this);
    m_controller = new monitor::MonitorController();
    m_controller->moveToThread(m_controllerThread);
    connect(m_controllerThread, &QThread::finished,
            m_controller, &QObject::deleteLater);
    connect(m_controllerThread, &QThread::started,
            m_controller, &monitor::MonitorController::startPolling);

    // 存储线程：采样/事件写入、历史查询、导出、清理都在这个线程里
    // 用同一个 SQLite 连接串行执行，不再每条记录新建连接。
    m_storageThread = new QThread(this);
    m_storageWorker = new monitor::StorageWorker(m_settingsStore.dataDirectory());
    m_storageWorker->moveToThread(m_storageThread);
    connect(m_storageThread, &QThread::started,
            m_storageWorker, &monitor::StorageWorker::start);
    connect(m_storageThread, &QThread::finished,
            m_storageWorker, &QObject::deleteLater);
    connect(m_storageWorker, &monitor::StorageWorker::storageReady,
            this, &MainWindow::handleStorageReady);
    connect(m_storageWorker, &monitor::StorageWorker::storageProblem,
            this, &MainWindow::handleStorageProblem);
    connect(m_storageWorker, &monitor::StorageWorker::recordsReady,
            this, &MainWindow::handleRecordsReady);
    connect(m_storageWorker, &monitor::StorageWorker::exportFinished,
            this, &MainWindow::handleExportFinished);
    connect(m_storageWorker, &monitor::StorageWorker::retentionFinished,
            this, &MainWindow::handleRetentionFinished);

    buildUi();
    connectSignals();
    refreshPorts();

    // 先把界面接线全部建好，再启动工作线程：避免线程在信号连接完成前
    // 就发出 statusChanged / storageReady 这类只在启动时发一次的信号。
    m_controllerThread->start();
    m_storageThread->start();

    m_ageTimer = new QTimer(this);
    m_ageTimer->setInterval(1000);
    connect(m_ageTimer, &QTimer::timeout, this, &MainWindow::updateResponseAge);
    m_ageTimer->start();

    // 历史数据保留：每天清理一次超出保留期的采样/事件，启动 5 秒后先清一次。
    m_cleanupTimer = new QTimer(this);
    m_cleanupTimer->setInterval(24 * 60 * 60 * 1000);
    connect(m_cleanupTimer, &QTimer::timeout, this, &MainWindow::runDataRetention);
    m_cleanupTimer->start();
    QTimer::singleShot(5000, this, &MainWindow::runDataRetention);
    appendLog(QStringLiteral("系统"), QStringLiteral("C++ / Qt 6 上位机已启动。"));
    if (!m_settingsWarning.isEmpty()) {
        appendLog(QStringLiteral("配置"), m_settingsWarning, QStringLiteral("error"));
    }
    appendLog(QStringLiteral("系统"),
              QStringLiteral("数据目录：%1").arg(m_settingsStore.dataDirectory()));
    appendLog(QStringLiteral("系统"),
              m_settings.controlOnlyMode
                  ? QStringLiteral("控制专用模式：FC05 单线圈控制 OUT0～OUT3。可用“演示模式”验证回包。")
                  : QStringLiteral("没有硬件时可点击“演示模式”进行完整功能测试。"));
    statusBar()->showMessage(QStringLiteral("就绪"));
}

MainWindow::~MainWindow()
{
    shutdown();
    if (m_controllerThread) {
        m_controllerThread->quit();
        m_controllerThread->wait();
    }
    if (m_storageThread) {
        m_storageThread->quit();
        m_storageThread->wait();
    }
}

QString MainWindow::dataDirectory() const
{
    return m_settingsStore.dataDirectory();
}

void MainWindow::buildUi()
{
    auto *root = new QWidget(this);
    root->setObjectName(QStringLiteral("appRoot"));
    auto *layout = new QVBoxLayout(root);
    layout->setContentsMargins(10, 10, 10, 8);
    layout->setSpacing(8);
    layout->addWidget(buildTopBar());

    m_tabs = new QTabWidget(root);
    m_monitorPage = new MonitorPage(m_settings, m_tabs);
    m_rulesPage = new RulesPage(&m_storage, m_settings, m_tabs);
    m_recordsPage = new RecordsPage(m_tabs);
    m_settingsPage = new SettingsPage(m_settings, m_tabs);
    m_tabs->addTab(m_monitorPage, QStringLiteral("实时监控"));
    m_tabs->addTab(m_rulesPage, QStringLiteral("自动规则"));
    m_tabs->addTab(m_recordsPage, QStringLiteral("历史记录"));
    m_tabs->addTab(m_settingsPage, QStringLiteral("参数设置"));
    m_tabs->setTabVisible(1, !m_settings.controlOnlyMode);
    m_tabs->setTabVisible(2, !m_settings.controlOnlyMode);

    auto *splitter = new QSplitter(Qt::Vertical, root);
    splitter->addWidget(m_tabs);
    splitter->addWidget(buildLogPanel());
    splitter->setStretchFactor(0, 1);
    splitter->setStretchFactor(1, 0);
    splitter->setSizes({680, 150});
    layout->addWidget(splitter, 1);
    setCentralWidget(root);
}

QWidget *MainWindow::buildTopBar()
{
    auto *bar = new QFrame(this);
    bar->setObjectName(QStringLiteral("topBar"));
    auto *layout = new QVBoxLayout(bar);
    layout->setContentsMargins(14, 10, 14, 11);
    layout->setSpacing(8);

    auto *header = new QHBoxLayout();
    auto *titles = new QVBoxLayout();
    titles->setSpacing(1);
    auto *title = new QLabel(QStringLiteral("RS485 / Modbus RTU 上位机"), bar);
    title->setObjectName(QStringLiteral("appTitle"));
    const QString subtitleText = m_settings.controlOnlyMode
        ? QStringLiteral("Modbus RTU · 直接控制 OUT0～OUT3")
        : QStringLiteral("实时采集 · 自动规则 · 历史记录 · 工业诊断");
    auto *subtitle = new QLabel(subtitleText, bar);
    subtitle->setObjectName(QStringLiteral("appSubtitle"));
    titles->addWidget(title);
    titles->addWidget(subtitle);
    header->addLayout(titles);
    header->addStretch(1);
    m_response = new QLabel(QStringLiteral("最近响应：--"), bar);
    m_response->setObjectName(QStringLiteral("appSubtitle"));
    header->addWidget(m_response);
    m_connectionStatus = new QLabel(QStringLiteral("未连接"), bar);
    m_connectionStatus->setObjectName(QStringLiteral("connectionStatus"));
    m_connectionStatus->setProperty("state", QStringLiteral("idle"));
    header->addWidget(m_connectionStatus);
    layout->addLayout(header);

    auto *controls = new QHBoxLayout();
    controls->setSpacing(7);
    controls->addWidget(new QLabel(QStringLiteral("串口"), bar));
    m_port = new QComboBox(bar);
    m_port->setMinimumWidth(210);
    // 串口扫描放到后台线程，这里先用配置文件里的端口占位，
    // 扫描完成后由 applyPortList() 覆盖，避免开界面时卡住。
    if (!m_settings.port.isEmpty() && m_settings.port != kSimulatorPort) {
        m_port->addItem(m_settings.port);
    }
    m_port->addItem(kSimulatorPort);
    controls->addWidget(m_port);
    auto *refresh = new QPushButton(QStringLiteral("刷新"), bar);
    connect(refresh, &QPushButton::clicked, this, &MainWindow::refreshPorts);
    controls->addWidget(refresh);
    controls->addSpacing(9);
    controls->addWidget(new QLabel(QStringLiteral("波特率"), bar));
    m_baud = new QComboBox(bar);
    m_baud->addItems({
        QStringLiteral("1200"), QStringLiteral("2400"),
        QStringLiteral("4800"), QStringLiteral("9600"),
        QStringLiteral("19200"), QStringLiteral("38400"),
        QStringLiteral("57600"), QStringLiteral("115200"),
        QStringLiteral("230400"),
    });
    m_baud->setEditable(true);
    m_baud->setValidator(new QIntValidator(300, 4000000, m_baud));
    m_baud->setCurrentText(QString::number(m_settings.baudrate));
    controls->addWidget(m_baud);
    controls->addSpacing(9);
    controls->addWidget(new QLabel(QStringLiteral("站号"), bar));
    m_slave = new QSpinBox(bar);
    m_slave->setRange(1, 247);
    m_slave->setValue(m_settings.slave);
    controls->addWidget(m_slave);
    controls->addSpacing(9);
    auto *demo = new QPushButton(QStringLiteral("演示模式"), bar);
    connect(demo, &QPushButton::clicked, this, &MainWindow::startDemo);
    controls->addWidget(demo);
    m_connect = new QPushButton(QStringLiteral("打开串口"), bar);
    m_connect->setProperty("role", QStringLiteral("primary"));
    connect(m_connect, &QPushButton::clicked,
            this, &MainWindow::toggleConnection);
    controls->addWidget(m_connect);
    controls->addStretch(1);
    layout->addLayout(controls);
    return bar;
}

QWidget *MainWindow::buildLogPanel()
{
    auto *panel = new QFrame(this);
    panel->setObjectName(QStringLiteral("groupPanel"));
    auto *layout = new QVBoxLayout(panel);
    layout->setContentsMargins(9, 7, 9, 8);
    layout->setSpacing(5);
    auto *header = new QHBoxLayout();
    auto *title = new QLabel(QStringLiteral("事件日志"), panel);
    title->setObjectName(QStringLiteral("groupTitle"));
    auto *note = new QLabel(QStringLiteral("普通模式不显示十六进制报文"), panel);
    note->setObjectName(QStringLiteral("appSubtitle"));
    auto *clear = new QPushButton(QStringLiteral("清空"), panel);
    connect(clear, &QPushButton::clicked, this, &MainWindow::clearLog);
    header->addWidget(title);
    header->addWidget(note);
    header->addStretch(1);
    header->addWidget(clear);
    layout->addLayout(header);
    m_log = new QTextEdit(panel);
    m_log->setObjectName(QStringLiteral("eventLog"));
    m_log->setReadOnly(true);
    m_log->document()->setMaximumBlockCount(600);
    layout->addWidget(m_log, 1);
    return panel;
}

void MainWindow::connectSignals()
{
    connect(m_monitorPage, &MonitorPage::commandToggled,
            this, &MainWindow::toggleCommand);
    connect(m_monitorPage, &MonitorPage::directToggled,
            this, &MainWindow::toggleDirect);
    connect(m_monitorPage, &MonitorPage::allOffRequested,
            this, &MainWindow::allOff);
    connect(m_rulesPage, &RulesPage::rulesChanged,
            this, &MainWindow::applyRules);
    connect(m_rulesPage, &RulesPage::autoEnabledChanged, this,
            [this](bool enabled) {
                m_settings.autoRulesEnabled = enabled;
                persistSettings();
                m_controller->setAutoRulesEnabled(enabled);
                appendLog(QStringLiteral("规则"),
                          enabled ? QStringLiteral("自动规则已启用。")
                                  : QStringLiteral("自动规则已停用。"));
            });
    connect(m_settingsPage, &SettingsPage::settingsSaved,
            this, &MainWindow::applySettings);
    // 历史记录页只负责展示：查询与导出都投递到存储线程执行。
    connect(m_recordsPage, &RecordsPage::refreshRequested, this,
            [this](const QString &day, const QString &deviceId) {
                QMetaObject::invokeMethod(m_storageWorker,
                                          [worker = m_storageWorker, day, deviceId] {
                                              worker->requestRecords(day, deviceId, 2000);
                                          },
                                          Qt::QueuedConnection);
            });
    connect(m_recordsPage, &RecordsPage::exportRequested, this,
            [this](bool events, const QString &path,
                   const QString &day, const QString &deviceId) {
                QMetaObject::invokeMethod(m_storageWorker,
                                          [worker = m_storageWorker, events, path, day, deviceId] {
                                              worker->requestExport(events, path, day, deviceId);
                                          },
                                          Qt::QueuedConnection);
            });
    connect(m_tabs, &QTabWidget::currentChanged, this, [this](int index) {
        if (m_tabs->widget(index) == m_recordsPage) {
            m_recordsPage->refresh();
        }
    });
    connect(m_controller, &monitor::MonitorController::statusChanged,
            this, &MainWindow::handleStatus);
    connect(m_controller, &monitor::MonitorController::sampleReceived,
            this, &MainWindow::handleSample);
    connect(m_controller, &monitor::MonitorController::eventOccurred,
            this, &MainWindow::handleEvent);
    connect(m_controller, &monitor::MonitorController::rawFrame,
            this, &MainWindow::handleRaw);
    connect(m_controller, &monitor::MonitorController::ruleStatesChanged,
            this, &MainWindow::handleRuleStates);
    connect(m_controller, &monitor::MonitorController::rulesApplied,
            this, [this](bool success) {
                if (!m_ruleUpdatePending) {
                    return;
                }
                if (success) {
                    m_rules = m_pendingRules;
                    m_lastAppliedRules = m_rules;
                    appendLog(
                        QStringLiteral("规则"),
                        QStringLiteral("规则列表已生效，共 %1 条。")
                            .arg(m_rules.size()));
                } else {
                    const bool restored = m_rulesPage->restoreRules(
                        m_lastAppliedRules);
                    m_rules = m_lastAppliedRules;
                    appendLog(
                        QStringLiteral("规则"),
                        restored
                            ? QStringLiteral("规则更新未生效，已恢复上一版本。")
                            : QStringLiteral("规则更新未生效，且数据库回滚失败。"),
                        restored ? QStringLiteral("warning")
                                 : QStringLiteral("error"));
                }
                m_pendingRules.clear();
                m_ruleUpdatePending = false;
                m_rulesPage->setEnabled(true);
            });
    connect(m_controller, &monitor::MonitorController::autoRulesApplied,
            this, [this](bool enabled) {
                if (m_settings.autoRulesEnabled != enabled) {
                    m_settings.autoRulesEnabled = enabled;
                    persistSettings();
                    m_rulesPage->setAutoRulesEnabled(enabled);
                    appendLog(
                        QStringLiteral("规则"),
                        QStringLiteral("自动规则状态未改变：输出安全释放失败。"),
                        QStringLiteral("error"));
                }
                m_lastAppliedSettings.autoRulesEnabled = enabled;
            });
    connect(m_controller, &monitor::MonitorController::settingsApplied,
            this, [this](const monitor::Settings &settings, bool success) {
                if (success) {
                    m_lastAppliedSettings = settings;
                    return;
                }
                m_settings = m_lastAppliedSettings;
                m_lastPushedSettings = m_settings;
                persistSettings();
                m_monitorPage->setSettings(m_settings);
                m_rulesPage->setSettings(m_settings);
                m_settingsPage->setSettings(m_settings);
                appendLog(
                    QStringLiteral("设置"),
                    QStringLiteral("通信模块拒绝应用参数：规则输出未能安全释放。"),
                    QStringLiteral("error"));
            });
    connect(m_controller, &monitor::MonitorController::commandResult,
            this, &MainWindow::handleCommandResult);
}

void MainWindow::refreshPorts()
{
    if (m_portScanRunning) {
        return;
    }
    // 逐个 CreateFileW 探测 COM1..COM256 在虚拟/蓝牙串口驱动下可能耗时数秒，
    // 必须放到后台线程，否则开界面就会假死。
    m_portScanRunning = true;
    statusBar()->showMessage(QStringLiteral("正在扫描串口…"));
    auto future = QtConcurrent::run([] {
        return monitor::availableSerialPorts();
    });
    auto *watcher = new QFutureWatcher<QStringList>(this);
    connect(watcher, &QFutureWatcher<QStringList>::finished, this,
            [this, watcher] {
                const QStringList ports = watcher->result();
                watcher->deleteLater();
                m_portScanRunning = false;
                applyPortList(ports);
            });
    watcher->setFuture(future);
}

void MainWindow::applyPortList(const QStringList &ports)
{
    QStringList values = ports;
    values.append(kSimulatorPort);
    if (!m_settings.port.isEmpty() && !values.contains(m_settings.port)) {
        values.prepend(m_settings.port);
    }
    const QString current = m_port->currentText();
    m_port->blockSignals(true);
    m_port->clear();
    m_port->addItems(values);
    int index = m_port->findText(current);
    if (index < 0) {
        index = m_port->findText(m_settings.port);
    }
    m_port->setCurrentIndex(index >= 0 ? index : 0);
    m_port->blockSignals(false);
    statusBar()->showMessage(
        QStringLiteral("发现 %1 个实际串口，演示模式始终可用。")
            .arg(ports.size()), 4000);
}

void MainWindow::toggleConnection()
{
    if (m_desiredConnected) {
        m_desiredConnected = false;
        // 断开需要先安全关闭全部输出（可能数秒），期间禁用按钮；
        // 否则第二次点击会落到下面的连接分支，把刚断开的串口又打开。
        m_connect->setEnabled(false);
        m_controller->disconnectDevice();
        m_monitorPage->setControlsEnabled(false);
        return;
    }
    const QString port = m_port->currentText().trimmed();
    if (port.isEmpty()) {
        QMessageBox::information(this, QStringLiteral("选择串口"),
                                 QStringLiteral("请选择串口或演示模式。"));
        return;
    }
    m_settings.port = port;
    bool baudOk = false;
    const int baudrate = m_baud->currentText().trimmed().toInt(&baudOk);
    if (!baudOk || baudrate < 300 || baudrate > 4000000) {
        QMessageBox::warning(
            this, QStringLiteral("波特率无效"),
            QStringLiteral("波特率必须是 300～4000000 之间的整数。"));
        return;
    }
    m_settings.baudrate = baudrate;
    m_settings.slave = m_slave->value();
    persistSettings();
    m_desiredConnected = true;
    m_connect->setEnabled(false);
    m_connect->setText(QStringLiteral("断开连接"));
    m_lastPushedSettings = m_settings;
    m_controller->updateSettings(m_settings);
    m_controller->updateRules(m_rules);
    m_controller->connectDevice(m_settings);
}

void MainWindow::startDemo()
{
    if (m_desiredConnected) {
        m_desiredConnected = false;
        m_controller->disconnectDevice();
    }
    const int index = m_port->findText(kSimulatorPort);
    if (index >= 0) {
        m_port->setCurrentIndex(index);
    }
    toggleConnection();
}

void MainWindow::toggleCommand(int index)
{
    if (m_settings.controlOnlyMode) {
        return;
    }
    if (m_workerState != QStringLiteral("connected")
        && m_workerState != QStringLiteral("online")) {
        return;
    }
    if (index < 0 || index >= m_settings.commandCount) {
        appendLog(QStringLiteral("控制"),
                  QStringLiteral("命令通道超出当前配置，操作已拒绝。"),
                  QStringLiteral("warning"));
        return;
    }
    monitor::ControlAction action;
    action.address = m_settings.commandAddress + index;
    action.state = !m_monitorPage->currentCommandStates().value(index);
    if (index < m_settings.commandNames.size()) {
        action.name = m_settings.commandNames.at(index);
    }
    m_controller->writeActions({action}, QStringLiteral("人工"));
}

void MainWindow::toggleDirect(int index, bool state)
{
    if (m_workerState != QStringLiteral("connected")
        && m_workerState != QStringLiteral("online")) {
        m_monitorPage->completeDirectCommand(index, false, state);
        return;
    }
    if (index < 0 || index >= m_settings.directOutputCount) {
        appendLog(QStringLiteral("控制"),
                  QStringLiteral("直接输出通道超出当前配置，操作已拒绝。"),
                  QStringLiteral("warning"));
        return;
    }
    monitor::ControlAction action;
    action.address = m_settings.directOutputAddress + index;
    action.state = state;
    m_pendingDirectStates[index] = state;
    if (index < m_settings.outputNames.size()) {
        action.name = m_settings.outputNames.at(index);
    }
    m_controller->writeActions({action}, QStringLiteral("OUT%1").arg(index));
}

void MainWindow::allOff()
{
    if (QMessageBox::question(
            this, QStringLiteral("全部关闭"),
            QStringLiteral("将关闭上位机控制的 OUT0～OUT3，是否继续？"),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No)
        != QMessageBox::Yes) {
        return;
    }
    QVector<monitor::ControlAction> actions;
    if (!m_settings.controlOnlyMode) {
        for (int index = 0; index < m_settings.commandCount; ++index) {
            actions.append({m_settings.commandAddress + index, false,
                            QStringLiteral("命令%1").arg(index + 1)});
        }
    }
    for (int index = 0; index < m_settings.directOutputCount; ++index) {
        actions.append({m_settings.directOutputAddress + index, false,
                        QStringLiteral("直接输出%1").arg(index + 1)});
    }
    m_controller->writeActions(actions, QStringLiteral("全部关闭"));
}

void MainWindow::applyRules(const QVector<monitor::Rule> &rules)
{
    if (m_ruleUpdatePending) {
        appendLog(QStringLiteral("规则"),
                  QStringLiteral("上一条规则更新尚未完成，请稍后重试。"),
                  QStringLiteral("warning"));
        return;
    }
    m_pendingRules = rules;
    m_ruleUpdatePending = true;
    m_rulesPage->setEnabled(false);
    m_controller->updateRules(rules);
    appendLog(QStringLiteral("规则"),
              QStringLiteral("正在应用规则列表，共 %1 条。").arg(rules.size()));
}

void MainWindow::applySettings(const monitor::Settings &settings)
{
    if (m_ruleUpdatePending) {
        m_settingsPage->setSettings(m_settings);
        QMessageBox::information(
            this, QStringLiteral("规则更新中"),
            QStringLiteral("请等待当前规则更新完成后再保存参数。"));
        return;
    }
    QStringList invalidRules;
    for (const monitor::Rule &rule : m_rules) {
        if (rule.channel < 1 || rule.channel > settings.adcChannelCount) {
            invalidRules.append(
                QStringLiteral("%1：AD 通道 %2").arg(rule.name).arg(rule.channel));
        }
        const bool targetInvalid =
            rule.targetType == QStringLiteral("direct")
                ? rule.targetIndex < 0
                    || rule.targetIndex >= settings.directOutputCount
                : rule.targetType != QStringLiteral("command")
                    || rule.targetIndex < 0
                    || rule.targetIndex >= settings.commandCount;
        if (targetInvalid) {
            // 界面上的目标序号是 1 起，日志/提示保持一致，避免“目标 command[0]”的困惑。
            invalidRules.append(
                QStringLiteral("%1：目标 %2[%3]")
                    .arg(rule.name, rule.targetType)
                    .arg(rule.targetIndex + 1));
        }
    }
    if (!invalidRules.isEmpty()) {
        m_settingsPage->setSettings(m_settings);
        QMessageBox::warning(
            this, QStringLiteral("设置与现有规则冲突"),
            QStringLiteral("以下规则会超出新配置范围，请先修改或停用规则：\n\n%1")
                .arg(invalidRules.join(QLatin1Char('\n'))));
        return;
    }
    // 只有串口线路参数变化才需要关闭输出并重开串口；其余参数在线生效。
    // 比较对象是“最近一次推送给通信模块的参数”，因此连续保存同一份串口参数
    // 只会重开一次串口（用“已确认生效”的参数比较会重复重开并再次关闭输出）。
    const bool reopen =
        monitor::requiresSerialReopen(m_lastPushedSettings, settings);
    m_settings = settings;
    m_lastPushedSettings = settings;
    persistSettings();
    m_monitorPage->setSettings(m_settings);
    m_rulesPage->setSettings(m_settings);
    m_settingsPage->setSettings(m_settings);
    if (reopen) {
        m_controller->updateSettings(m_settings);
    } else {
        m_controller->updateLocalSettings(m_settings);
    }
    m_controller->updateRules(m_rules);
    appendLog(QStringLiteral("设置"),
              reopen
                  ? QStringLiteral("串口参数已变化，将安全关闭输出并重新连接。")
                  : QStringLiteral("参数已在线生效，串口保持连接、输出状态未受影响。"));
    QMessageBox::information(
        this, QStringLiteral("设置已保存"),
        reopen
            ? QStringLiteral("端口/波特率/数据位/校验/停止位已变化，\n"
                             "通信模块会先安全关闭全部输出，再重新打开串口。")
            : QStringLiteral("新参数已在线生效，串口保持连接，输出状态不受影响。"));
}

void MainWindow::persistSettings()
{
    QString error;
    if (!m_settingsStore.save(m_settings, &error)) {
        appendLog(QStringLiteral("配置"),
                  QStringLiteral("保存配置失败：%1").arg(error),
                  QStringLiteral("error"));
    }
}

void MainWindow::handleStatus(const QString &state, const QString &message)
{
    m_workerState = state;
    QString label = message;
    QString health = QStringLiteral("idle");
    if (state == QStringLiteral("online")) {
        label = QStringLiteral("在线");
        health = QStringLiteral("ok");
    } else if (state == QStringLiteral("connected")) {
        label = QStringLiteral("已连接");
        health = QStringLiteral("ok");
    } else if (state == QStringLiteral("connecting")) {
        label = QStringLiteral("正在连接…");
        health = QStringLiteral("busy");
    } else if (state == QStringLiteral("waiting")
               || state == QStringLiteral("offline")
               || state == QStringLiteral("reconnecting")) {
        label = state == QStringLiteral("offline")
            ? QStringLiteral("设备离线，自动重连")
            : state == QStringLiteral("reconnecting")
                ? QStringLiteral("连接失败，自动重连")
                : QStringLiteral("通信异常，等待响应");
        health = QStringLiteral("error");
    } else if (state == QStringLiteral("safety")) {
        health = QStringLiteral("error");
    } else if (state == QStringLiteral("disconnected")) {
        label = QStringLiteral("未连接");
    }
    m_connectionStatus->setText(label);
    m_connectionStatus->setProperty("state", health);
    repolish(m_connectionStatus);
    statusBar()->showMessage(message);
    m_monitorPage->setControlsEnabled(state == QStringLiteral("connected")
                                      || state == QStringLiteral("online"));
    m_connect->setText(!m_desiredConnected
                       || state == QStringLiteral("disconnected")
        ? QStringLiteral("打开串口")
        : QStringLiteral("断开连接"));
    // 连接/断开动作完成（或已进入重连等待）后恢复按钮。
    m_connect->setEnabled(true);
}

void MainWindow::handleSample(const monitor::Sample &sample)
{
    m_monitorPage->updateSample(sample);
    // 投递到单一存储线程，由它批量落库；不再每条记录开线程 + 新建连接。
    QMetaObject::invokeMethod(m_storageWorker,
                              [worker = m_storageWorker, sample] {
                                  worker->submitSample(sample);
                              },
                              Qt::QueuedConnection);
    const QString stamp = sample.timestamp.mid(11, 8);
    m_response->setText(QStringLiteral("最近响应：%1").arg(stamp));
    if (m_tabs->currentWidget() == m_recordsPage) {
        m_recordsPage->scheduleRefresh();
    }
}

void MainWindow::handleEvent(const monitor::Event &event)
{
    appendLog(event.category, event.message, event.level);
    QMetaObject::invokeMethod(m_storageWorker,
                              [worker = m_storageWorker, event] {
                                  worker->submitEvent(event);
                              },
                              Qt::QueuedConnection);
}

void MainWindow::handleRaw(const QString &direction, const QByteArray &data)
{
    QStringList bytes;
    for (char byte : data) {
        bytes.append(QStringLiteral("%1")
                         .arg(static_cast<unsigned char>(byte), 2, 16,
                              QLatin1Char('0'))
                         .toUpper());
    }
    appendLog(direction, bytes.join(QLatin1Char(' ')), QStringLiteral("raw"));
}

void MainWindow::handleRuleStates(
    const QHash<int, monitor::RulePublicState> &states)
{
    m_rulesPage->updateRuleStates(states);
}

void MainWindow::handleCommandResult(const QString &source,
                                     bool success,
                                     const QString &message)
{
    if (source == QStringLiteral("全部关闭")) {
        for (int index = 0; index < m_settings.directOutputCount; ++index) {
            m_monitorPage->completeDirectCommand(index, success, false);
        }
        statusBar()->showMessage(
            success ? QStringLiteral("MCU 已确认 OUT0～OUT3 全部关闭")
                    : QStringLiteral("全关命令未全部确认，输出状态未知"),
            5000);
    } else if (source.startsWith(QStringLiteral("OUT"))) {
        bool ok = false;
        const int index = source.mid(3).toInt(&ok);
        if (ok && index >= 0 && index < m_settings.directOutputCount) {
            const bool state = m_pendingDirectStates.at(index);
            m_monitorPage->completeDirectCommand(index, success, state);
            statusBar()->showMessage(
                success
                    ? QStringLiteral("MCU 已确认 OUT%1 %2")
                          .arg(index)
                          .arg(state ? QStringLiteral("ON")
                                     : QStringLiteral("OFF"))
                    : QStringLiteral("OUT%1 未收到有效确认，结果未知").arg(index),
                5000);
        }
    }
    appendLog(QStringLiteral("控制"), QStringLiteral("%1：%2").arg(source, message),
              success ? QStringLiteral("info") : QStringLiteral("warning"));
}

void MainWindow::appendLog(const QString &category,
                           const QString &message,
                           const QString &level)
{
    QColor color(QStringLiteral("#34495b"));
    if (level == QStringLiteral("warning")) {
        color = QColor(QStringLiteral("#936200"));
    } else if (level == QStringLiteral("error")) {
        color = QColor(QStringLiteral("#b42318"));
    } else if (level == QStringLiteral("raw")) {
        color = QColor(QStringLiteral("#176ea6"));
    } else if (level == QStringLiteral("debug")) {
        color = QColor(QStringLiteral("#647689"));
    }
    const QString stamp = QTime::currentTime().toString(QStringLiteral("HH:mm:ss"));
    m_log->setTextColor(color);
    m_log->append(QStringLiteral("%1 [%2] %3").arg(stamp, category, message));
    QScrollBar *bar = m_log->verticalScrollBar();
    bar->setValue(bar->maximum());
}

void MainWindow::clearLog()
{
    m_log->clear();
}

void MainWindow::runDataRetention()
{
    if (m_retentionRunning) {
        return;
    }
    m_retentionRunning = true;
    QMetaObject::invokeMethod(m_storageWorker,
                              [worker = m_storageWorker] {
                                  worker->runRetention(90);
                              },
                              Qt::QueuedConnection);
}

void MainWindow::handleStorageReady(bool ok, const QString &message)
{
    m_storageReady = ok;
    if (ok) {
        appendLog(QStringLiteral("存储"),
                  QStringLiteral("存储线程已就绪（SQLite 单连接串行写入）。"));
        return;
    }
    appendLog(QStringLiteral("存储"), message, QStringLiteral("error"));
    QMessageBox::warning(
        this, QStringLiteral("数据存储初始化失败"),
        QStringLiteral("%1\n\n程序仍可连接设备并查看实时数据，"
                       "但采样与事件不会写入历史记录。\n数据目录：%2")
            .arg(message, m_settingsStore.dataDirectory()));
}

void MainWindow::handleStorageProblem(const QString &level, const QString &message)
{
    appendLog(QStringLiteral("存储"), message,
              level == QStringLiteral("error") ? QStringLiteral("error")
                                               : QStringLiteral("warning"));
}

void MainWindow::handleRecordsReady(const QVector<monitor::DataRow> &rows,
                                    const QVector<monitor::EventRow> &events,
                                    const QStringList &devices)
{
    m_recordsPage->setSnapshot(rows, events, devices);
}

void MainWindow::handleExportFinished(bool ok,
                                      int rows,
                                      const QString &path,
                                      const QString &error)
{
    m_recordsPage->setExportResult(ok, rows, path, error);
    if (!ok) {
        appendLog(QStringLiteral("存储"),
                  QStringLiteral("导出失败：%1").arg(error),
                  QStringLiteral("error"));
        return;
    }
    appendLog(QStringLiteral("存储"),
              QStringLiteral("已导出 %1 条记录到 %2").arg(rows).arg(path));
}

void MainWindow::handleRetentionFinished(int removed,
                                         const QString &warning,
                                         const QString &error)
{
    m_retentionRunning = false;
    if (!error.isEmpty()) {
        appendLog(QStringLiteral("存储"),
                  QStringLiteral("清理历史数据失败：%1").arg(error),
                  QStringLiteral("warning"));
        return;
    }
    if (!warning.isEmpty()) {
        appendLog(QStringLiteral("存储"),
                  QStringLiteral("清理历史数据：%1").arg(warning),
                  QStringLiteral("warning"));
    }
    if (removed > 0) {
        appendLog(QStringLiteral("存储"),
                  QStringLiteral("已清理 90 天前的历史记录 %1 条。").arg(removed));
    }
}

void MainWindow::updateResponseAge()
{
    const QDateTime sampleTime = m_monitorPage->lastSampleTime();
    if (!sampleTime.isValid()) {
        return;
    }
    const qint64 age = std::max<qint64>(
        0, sampleTime.secsTo(QDateTime::currentDateTime()));
    m_response->setText(
        QStringLiteral("最近响应：%1 (%2s 前)")
            .arg(sampleTime.toString(QStringLiteral("HH:mm:ss")))
            .arg(age));
}

void MainWindow::shutdown()
{
    if (m_shuttingDown) {
        return;
    }
    m_shuttingDown = true;
    if (m_ageTimer) {
        m_ageTimer->stop();
    }
    if (m_cleanupTimer) {
        m_cleanupTimer->stop();
    }
    if (m_ruleUpdatePending) {
        m_rulesPage->restoreRules(m_lastAppliedRules);
    }
    persistSettings();
    if (m_controller) {
        m_controller->stop();
        QMetaObject::invokeMethod(
            m_controller, &monitor::MonitorController::shutdownWorker,
            Qt::BlockingQueuedConnection);
        if (!m_controller->shutdownSafe()) {
            appendLog(
                QStringLiteral("安全"),
                QStringLiteral("退出前未能确认全部输出关闭。"),
                QStringLiteral("error"));
        }
    }
    // 控制器在 shutdownWorker() 里可能已投递“未能确认全部输出关闭”等事件，
    // 它们此刻还排在 GUI 事件队列里。先派发一轮，让这些事件进入存储线程的
    // 待处理队列，再阻塞关闭存储线程，否则退出前最后几条事件不会落库。
    QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents);
    // 采集停止后再把存储缓冲落盘并关闭连接。
    if (m_storageWorker) {
        QMetaObject::invokeMethod(m_storageWorker,
                                  &monitor::StorageWorker::shutdown,
                                  Qt::BlockingQueuedConnection);
    }
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    if (m_workerState == QStringLiteral("safety")) {
        const auto choice = QMessageBox::warning(
            this, QStringLiteral("输出安全状态未确认"),
            QStringLiteral("设备输出是否全部关闭尚未得到确认。"
                           "现在退出可能导致设备保持在未知状态。\n\n"
                           "确定仍要退出吗？"),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
        if (choice != QMessageBox::Yes) {
            event->ignore();
            return;
        }
    }
    shutdown();
    event->accept();
}

} // namespace ui

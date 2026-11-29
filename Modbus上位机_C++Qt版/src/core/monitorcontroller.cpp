#include "core/monitorcontroller.h"

#include <QDateTime>
#include <QElapsedTimer>
#include <QMutexLocker>
#include <QThread>

#include <algorithm>
#include <memory>

namespace monitor {

namespace {

const QString kSimulatorPort = QStringLiteral("演示模式（无硬件）");

// 退出/断开时安全关闭全部输出的总预算：预算之内尽量确认每一路 OFF，
// 超出后不再逐路等待串口超时，避免界面长时间“未响应”。
constexpr int kShutdownBudgetMs = 3000;

// 断线时重复的失败信息限流间隔。
constexpr int kRetryReportIntervalMs = 60000;
constexpr int kFailureReportIntervalMs = 30000;
// 连续成功多少次才认为“故障已过去”。若成功一次就清空，
// “失败-成功-失败”交替会让 reasonChanged 每次都成立，等于绕过限流。
constexpr int kSuccessesToClearError = 3;

void sleepInterruptible(int milliseconds, const std::atomic<bool> &stopping)
{
    QElapsedTimer timer;
    timer.start();
    while (!stopping.load() && timer.elapsed() < milliseconds) {
        // 必须夹到 [0, 2]：两次 elapsed() 之间若跨过毫秒边界，差值为负，
        // 强转 unsigned long 会变成近乎“永久”的 sleep，把工作线程挂死。
        const qint64 remaining = milliseconds - timer.elapsed();
        QThread::msleep(
            static_cast<unsigned long>(std::clamp<qint64>(remaining, 0, 2)));
    }
}

QByteArray readExact(ISerialChannel &channel,
                     int count,
                     int timeoutMs,
                     const std::atomic<bool> &stopping)
{
    QByteArray result;
    QElapsedTimer timer;
    timer.start();
    while (!stopping.load() && result.size() < count
           && timer.elapsed() < timeoutMs) {
        const int remaining = count - result.size();
        const QByteArray chunk = channel.read(remaining);
        if (chunk.isEmpty()) {
            // A real serial port blocks according to its configured timeout.
            // Keep this loop bounded so a disconnected adapter cannot stall
            // the UI for more than the configured turnaround period.
            QThread::msleep(2);
        } else {
            result.append(chunk);
        }
    }
    return result;
}

} // namespace

MonitorController::MonitorController(QObject *parent)
    : QObject(parent)
{
}

MonitorController::~MonitorController()
{
    // Ensure the polling timer is gone even if stop() was not called.
    if (m_timer) {
        m_timer->stop();
        delete m_timer;
        m_timer = nullptr;
    }
    m_stopping.store(true);
    closeChannel();
}

void MonitorController::startPolling()
{
    if (m_timer) {
        return;
    }
    // Created on the worker thread so it is owned/affined there.
    m_timer = new QTimer(this);
    m_timer->setInterval(40);
    connect(m_timer, &QTimer::timeout, this, &MonitorController::process);
    m_timer->start();
}

void MonitorController::connectDevice(const Settings &settings)
{
    PendingCommand command;
    command.type = PendingCommand::Type::Connect;
    command.settings = settings;
    enqueue(std::move(command));
}

void MonitorController::disconnectDevice()
{
    PendingCommand command;
    command.type = PendingCommand::Type::Disconnect;
    enqueue(std::move(command));
}

void MonitorController::updateSettings(const Settings &settings)
{
    PendingCommand command;
    command.type = PendingCommand::Type::Settings;
    command.settings = settings;
    enqueue(std::move(command));
}

void MonitorController::updateLocalSettings(const Settings &settings)
{
    PendingCommand command;
    command.type = PendingCommand::Type::LocalSettings;
    command.settings = settings;
    enqueue(std::move(command));
}

void MonitorController::updateRules(const QVector<Rule> &rules)
{
    PendingCommand command;
    command.type = PendingCommand::Type::Rules;
    command.rules = rules;
    enqueue(std::move(command));
}

void MonitorController::setAutoRulesEnabled(bool enabled)
{
    PendingCommand command;
    command.type = PendingCommand::Type::AutoRules;
    command.enabled = enabled;
    enqueue(std::move(command));
}

void MonitorController::writeActions(const QVector<ControlAction> &actions,
                                     const QString &source)
{
    PendingCommand command;
    command.type = PendingCommand::Type::Write;
    command.actions = actions;
    command.source = source;
    enqueue(std::move(command));
}

void MonitorController::stop()
{
    // Abort a possibly active transaction. The worker remains alive so a
    // blocking queued shutdownWorker() call can still perform the final OFF
    // writes on the worker thread.
    m_abortIo.store(true);
}

void MonitorController::shutdownWorker()
{
    bool safe = true;
    m_abortIo.store(false);
    m_desired = false;
    m_ioDeadline = QDateTime::currentMSecsSinceEpoch() + kShutdownBudgetMs;
    if (m_channel) {
        safe = allOff();
        if (!safe) {
            m_safetyReleaseUnconfirmed = true;
            if (!m_hasSafetySettings) {
                m_safetySettings = m_settings;
                m_hasSafetySettings = true;
            }
            emitEvent(
                QStringLiteral("connection"), QStringLiteral("error"),
                QStringLiteral("退出前未能确认全部输出关闭"));
        }
        m_ruleEngine.reset();
        emit ruleStatesChanged({});
        closeChannel();
    }
    if (m_timer) {
        m_timer->stop();
    }
    m_ioDeadline = 0;
    m_shutdownSafe.store(safe);
    m_stopping.store(true);
}

void MonitorController::enqueue(PendingCommand command)
{
    QMutexLocker locker(&m_commandMutex);
    m_commands.append(std::move(command));
}

void MonitorController::process()
{
    if (m_stopping.load()) {
        return;
    }
    handleCommands();
    if (m_stopping.load()) {
        return;
    }
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (m_lastNowMs > 0 && now < m_lastNowMs) {
        // 墙钟被回拨（NTP 校时/手工改时间）时，所有“到期时间”都会落到未来，
        // 会把轮询与重连整个冻住；这里立即解除等待并清空限流记录。
        m_nextPollAt = 0;
        m_nextOpenAt = 0;
        m_reportTimes.clear();
    }
    m_lastNowMs = now;
    if (m_desired && !m_channel && now >= m_nextOpenAt) {
        tryOpenChannel();
    }
    if (m_desired && m_channel && now >= m_nextPollAt) {
        pollOnce();
    }
}

void MonitorController::handleCommands()
{
    QVector<PendingCommand> commands;
    {
        QMutexLocker locker(&m_commandMutex);
        commands.swap(m_commands);
    }
    for (const PendingCommand &command : commands) {
        if (m_stopping.load()) {
            break;
        }
        switch (command.type) {
        case PendingCommand::Type::Connect:
            m_settings = command.settings;
            closeChannel();
            m_desired = true;
            m_nextOpenAt = 0;
            m_reconnectIndex = 0;
            m_offlineFailures = 0;
            // 换了设备/重新连接：上一段会话的失败信息不再适用，
            // 否则新设备的第一次失败会被限流当成“重复”吞掉。
            m_lastPollError.clear();
            m_consecutiveSuccesses = 0;
            transition(QStringLiteral("connecting"),
                       QStringLiteral("正在打开串口"));
            break;
        case PendingCommand::Type::Disconnect: {
            m_desired = false;
            m_lastPollError.clear();
            m_consecutiveSuccesses = 0;
            bool releaseOk = true;
            if (m_channel) {
                const bool configuredOutputsOff =
                    allOff();
                const bool ruleOutputsOff =
                    releaseOwnedOutputs(
                        QStringLiteral("断开连接前释放规则输出"), true);
                releaseOk = configuredOutputsOff && ruleOutputsOff;
                if (!releaseOk) {
                    emitEvent(
                        QStringLiteral("connection"), QStringLiteral("error"),
                        QStringLiteral("断开前未能确认全部输出关闭"));
                } else {
                    m_safetyReleaseUnconfirmed = false;
                    m_hasSafetySettings = false;
                }
            }
            closeChannel();
            transition(releaseOk ? QStringLiteral("disconnected")
                                 : QStringLiteral("safety"),
                       releaseOk
                           ? QStringLiteral("串口已关闭")
                           : QStringLiteral("串口已关闭，但输出安全状态未确认"));
            emitEvent(
                QStringLiteral("connection"),
                releaseOk ? QStringLiteral("info") : QStringLiteral("warning"),
                releaseOk
                    ? QStringLiteral("串口已关闭")
                    : QStringLiteral("串口已关闭，但输出安全状态未确认"));
            break;
        }
        case PendingCommand::Type::Settings:
            if (m_desired && m_channel
                && (!allOff()
                    || !releaseOwnedOutputs(
                        QStringLiteral("参数变更前释放规则输出"), true))) {
                emitEvent(
                    QStringLiteral("connection"), QStringLiteral("error"),
                    QStringLiteral("参数变更已取消：输出未能安全关闭"));
                emit settingsApplied(m_settings, false);
                closeChannel();
                m_nextOpenAt = 0;
                transition(QStringLiteral("safety"),
                           QStringLiteral("输出安全状态未确认，正在重新初始化"));
                break;
            }
            m_settings = command.settings;
            m_lastPollError.clear();
            m_consecutiveSuccesses = 0;
            if (m_desired) {
                closeChannel();
                m_nextOpenAt = 0;
                m_reconnectIndex = 0;
                transition(QStringLiteral("connecting"),
                           QStringLiteral("正在应用新参数"));
            }
            emit settingsApplied(m_settings, true);
            break;
        case PendingCommand::Type::LocalSettings:
            // 端口/波特率/数据位/校验/停止位都没变：直接换参数即可，
            // 既不关闭输出也不重开串口（避免“只改轮询间隔也把输出全关掉”）。
            m_settings = command.settings;
            m_lastPollError.clear();
            m_consecutiveSuccesses = 0;
            emit settingsApplied(m_settings, true);
            break;
        case PendingCommand::Type::Rules:
            if (m_safetyReleaseUnconfirmed) {
                emitEvent(
                    QStringLiteral("rule"), QStringLiteral("error"),
                    QStringLiteral("输出安全状态未确认，规则更新被拒绝"));
                emit rulesApplied(false);
                break;
            }
            if (m_channel && !releaseOwnedOutputs(
                    QStringLiteral("规则更新前释放输出"))) {
                emitEvent(
                    QStringLiteral("rule"), QStringLiteral("error"),
                    QStringLiteral("规则更新已取消：旧规则输出未能安全释放"));
                emit commandResult(
                    QStringLiteral("规则更新"), false,
                    QStringLiteral("旧规则输出未能安全释放，更新未生效"));
                closeChannel();
                m_nextOpenAt = 0;
                transition(QStringLiteral("safety"),
                           QStringLiteral("输出安全状态未确认，正在重新初始化"));
                emit rulesApplied(false);
                break;
            }
            m_rules = command.rules;
            m_ruleEngine.reset();
            emit ruleStatesChanged({});
            emit rulesApplied(true);
            break;
        case PendingCommand::Type::AutoRules:
            if (!command.enabled && m_settings.autoRulesEnabled) {
                if (m_safetyReleaseUnconfirmed) {
                    emitEvent(
                        QStringLiteral("rule"), QStringLiteral("error"),
                        QStringLiteral("输出安全状态未确认，不能停用自动规则"));
                    emit autoRulesApplied(true);
                    break;
                }
                if (m_channel && !releaseOwnedOutputs(
                        QStringLiteral("自动规则停用前释放输出"))) {
                    emitEvent(
                        QStringLiteral("rule"), QStringLiteral("error"),
                        QStringLiteral("自动规则停用失败：输出未能安全释放，"
                                       "规则仍保持启用"));
                    closeChannel();
                    m_nextOpenAt = 0;
                    transition(QStringLiteral("safety"),
                               QStringLiteral("输出安全状态未确认，正在重新初始化"));
                    emit autoRulesApplied(true);
                    break;
                }
                m_ruleEngine.reset();
                emit ruleStatesChanged({});
            }
            m_settings.autoRulesEnabled = command.enabled;
            emit autoRulesApplied(command.enabled);
            break;
        case PendingCommand::Type::Write:
            if (m_safetyReleaseUnconfirmed) {
                emitEvent(QStringLiteral("command"), QStringLiteral("error"),
                          QStringLiteral("输出安全状态未确认，控制命令被拒绝"));
                emit commandResult(command.source, false,
                                   QStringLiteral("输出安全状态未确认"));
            } else if (!m_channel) {
                emitEvent(QStringLiteral("command"), QStringLiteral("error"),
                          QStringLiteral("串口未连接，控制命令未发送"));
                emit commandResult(command.source, false,
                                   QStringLiteral("串口未连接"));
            } else {
                executeActions(command.actions, command.source);
            }
            break;
        }
    }
}

void MonitorController::tryOpenChannel()
{
    if (m_safetyReleaseUnconfirmed && m_hasSafetySettings
        && m_settings.deviceId() != m_safetySettings.deviceId()) {
        const int delay = reconnectDelay(m_reconnectIndex);
        m_nextOpenAt = QDateTime::currentMSecsSinceEpoch() + delay;
        transition(
            QStringLiteral("safety"),
            QStringLiteral("输出安全状态未确认，请重新连接原设备 %1")
                .arg(m_safetySettings.deviceId()));
        return;
    }
    m_simulatorEnabled = m_settings.port == kSimulatorPort;
    transition(QStringLiteral("connecting"),
               QStringLiteral("正在连接设备"));
    try {
        if (m_simulatorEnabled) {
            m_channel = std::make_unique<SimulatorSerial>(m_settings.slave);
        } else {
            m_channel = openSerialChannel(m_settings);
        }
    } catch (const std::exception &error) {
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        const int delay = reconnectDelay(m_reconnectIndex++);
        m_nextOpenAt = now + delay;
        const QString detail = QString::fromUtf8(error.what());
        const QString message =
            QStringLiteral("连接失败：%1；%2 秒后重试")
                .arg(detail)
                .arg(delay / 1000.0);
        // 状态栏每次都刷新（用户能看到重试倒计时），但日志/数据库里的
        // 失败记录按间隔限流：端口选错时不该每秒往事件表写一条。
        transition(QStringLiteral("reconnecting"), message);
        if (shouldReport(QStringLiteral("open-failure"), now,
                         kFailureReportIntervalMs)) {
            emitEvent(QStringLiteral("connection"), QStringLiteral("error"), message);
        }
        return;
    }

    m_offlineFailures = 0;
    m_reconnectIndex = 0;
    m_nextPollAt = 0;
    const bool requiresSafeInitialization =
        m_settings.safeOutputsOnConnect || m_safetyReleaseUnconfirmed;
    bool safeInitializationOk = !requiresSafeInitialization
        || allOff();
    if (safeInitializationOk && m_safetyReleaseUnconfirmed) {
        safeInitializationOk =
            releaseOwnedOutputs(
                QStringLiteral("安全初始化补充释放"), true);
    }
    if (!safeInitializationOk) {
        closeChannel();
        const int delay = reconnectDelay(m_reconnectIndex++);
        m_nextOpenAt = QDateTime::currentMSecsSinceEpoch() + delay;
        const QString message =
            QStringLiteral("安全初始化失败，控制功能未启用；%1 秒后重试")
                .arg(delay / 1000.0);
        transition(QStringLiteral("reconnecting"), message);
        if (shouldReport(QStringLiteral("safe-init-failure"),
                         QDateTime::currentMSecsSinceEpoch(),
                         kFailureReportIntervalMs)) {
            emitEvent(QStringLiteral("connection"), QStringLiteral("error"), message);
        }
        return;
    }
    if (requiresSafeInitialization) {
        m_safetyReleaseUnconfirmed = false;
        m_hasSafetySettings = false;
    }
    m_ruleEngine.reset();
    emit ruleStatesChanged({});
    transition(QStringLiteral("connected"),
               QStringLiteral("串口已连接"));
    // 反复“连上→无响应→断开”时，连接成功事件同样需要限流。
    if (shouldReport(QStringLiteral("connected"),
                     QDateTime::currentMSecsSinceEpoch(),
                     kFailureReportIntervalMs)) {
        emitEvent(QStringLiteral("connection"), QStringLiteral("info"),
                  QStringLiteral("设备已连接：%1").arg(m_settings.deviceId()));
    }
}

void MonitorController::pollOnce()
{
    if (!m_channel) {
        return;
    }
    if (m_settings.controlOnlyMode) {
        m_nextPollAt = QDateTime::currentMSecsSinceEpoch()
            + std::max(200, m_settings.pollMs);
        return;
    }
    try {
        const Settings settings = m_settings;
        const int channelCount = settings.adcChannelCount;
        const int sampleCount = settings.adcSamplesPerChannel;
        const int adcCount = channelCount * sampleCount
            + (settings.adcStatusRegister ? 1 : 0);
        const QByteArray adcRequest = settings.adcFunction == 4
            ? readInputRegisters(settings.slave, settings.adcAddress, adcCount)
            : readHoldingRegisters(settings.slave, settings.adcAddress, adcCount);
        const QVector<quint16> adc = readRegistersWithRetries(
            adcRequest, QStringLiteral("读取 AD"), adcCount, settings.adcFunction);
        const QVector<bool> inputs = readBitsWithRetries(
            readDiscreteInputs(settings.slave, settings.inputAddress,
                               settings.inputCount),
            QStringLiteral("读取输入"),
            settings.inputCount,
            2);
        const QVector<bool> outputs = readBitsWithRetries(
            readCoils(settings.slave, settings.outputAddress,
                      settings.outputCount),
            QStringLiteral("读取输出"),
            settings.outputCount,
            1);
        const QVector<bool> commands = readBitsWithRetries(
            readCoils(settings.slave, settings.commandAddress,
                      settings.commandCount),
            QStringLiteral("读取命令状态"),
            settings.commandCount,
            1);

        const Sample sample = buildSample(adc, inputs, outputs, commands);
        m_offlineFailures = 0;
        m_reconnectIndex = 0;
        // 连续多轮成功才清空“上次失败原因”，否则失败/成功交替会让
        // “原因变化”每次都成立，等于绕过 30 秒限流把日志和数据库刷爆。
        if (++m_consecutiveSuccesses >= kSuccessesToClearError) {
            m_lastPollError.clear();
        }
        emit sampleReceived(sample);
        transition(m_safetyReleaseUnconfirmed
                       ? QStringLiteral("safety")
                       : QStringLiteral("online"),
                   m_safetyReleaseUnconfirmed
                       ? QStringLiteral("输出安全状态未确认")
                       : QStringLiteral("通信正常"));

        if (settings.autoRulesEnabled && !m_rules.isEmpty()
            && !m_safetyReleaseUnconfirmed) {
            const QHash<int, RulePublicState> states = m_ruleEngine.evaluate(
                m_rules,
                sample.adcAverages,
                QDateTime::currentMSecsSinceEpoch(),
                settings,
                [this](int address, bool state, int) {
                    return writeOne(address, state, QStringLiteral("规则"));
                },
                [this](const QString &level, const QString &message) {
                    emitEvent(QStringLiteral("rule"), level, message);
                },
                sample.adcValid);
            emit ruleStatesChanged(states);
        }
        m_nextPollAt = QDateTime::currentMSecsSinceEpoch()
            + std::max(200, settings.pollMs);
    } catch (const std::exception &error) {
        if (m_stopping.load()) {
            return;
        }
        ++m_offlineFailures;
        m_consecutiveSuccesses = 0;
        const QString detail = QString::fromUtf8(error.what());
        const QString message =
            QStringLiteral("通信失败 %1/%2：%3")
                .arg(m_offlineFailures)
                .arg(m_settings.offlineAfter)
                .arg(detail);
        transition(QStringLiteral("waiting"), message);
        // 失败原因变化时立即上报；原因不变时每 30 秒最多一条，
        // 否则无硬件/掉线时日志与事件表会被瞬间刷爆。
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        const bool reasonChanged = detail != m_lastPollError;
        m_lastPollError = detail;
        if (reasonChanged
            || shouldReport(QStringLiteral("poll-failure"), now,
                            kFailureReportIntervalMs)) {
            emitEvent(QStringLiteral("communication"), QStringLiteral("error"),
                      QStringLiteral("采集失败：%1").arg(detail));
        }
        if (m_offlineFailures >= m_settings.offlineAfter) {
            // Once communication is lost, the last output state is no longer
            // trustworthy. Force the next reconnect through the original
            // device and a full OFF initialization.
            m_safetyReleaseUnconfirmed = true;
            m_safetySettings = m_settings;
            m_hasSafetySettings = true;
            closeChannel();
            const int delay = reconnectDelay(m_reconnectIndex++);
            m_nextOpenAt = QDateTime::currentMSecsSinceEpoch() + delay;
            m_offlineFailures = 0;
            m_consecutiveSuccesses = 0;
            // 这里刻意不清 m_lastPollError：否则“离线→重连→再离线”的抖动
            // 会让下一轮必然判定为“原因变化”，绕过 30 秒限流持续刷事件。
            // 串口已关闭：规则引擎的计时与占用状态全部失效，必须清空，
            // 重连时 tryOpenChannel() 会重新做安全初始化。
            m_ruleEngine.reset();
            emit ruleStatesChanged({});
            transition(QStringLiteral("offline"),
                       QStringLiteral("设备离线，%1 秒后重连")
                           .arg(delay / 1000.0));
            if (shouldReport(QStringLiteral("offline"), now,
                             kFailureReportIntervalMs)) {
                emitEvent(QStringLiteral("communication"), QStringLiteral("error"),
                          QStringLiteral("连续无有效响应，设备离线"));
            }
        } else {
            m_nextPollAt = QDateTime::currentMSecsSinceEpoch()
                + std::max(200, m_settings.pollMs);
        }
    }
}
Sample MonitorController::buildSample(const QVector<quint16> &adcRegisters,
                                      const QVector<bool> &inputs,
                                      const QVector<bool> &outputs,
                                      const QVector<bool> &commands) const
{
    Sample sample;
    sample.timestamp = timestampNow();
    sample.deviceId = m_settings.deviceId();
    sample.adcSamples = m_settings.adcSamplesPerChannel;
    sample.inputs = inputs;
    sample.outputs = outputs;
    sample.commandStates = commands;
    const int sampleCount = std::max(1, m_settings.adcSamplesPerChannel);
    const int channelCount = std::min(
        m_settings.adcChannelCount,
        std::max(0, static_cast<int>(adcRegisters.size() / sampleCount)));
    for (int channel = 0; channel < channelCount; ++channel) {
        const QVector<quint16> values =
            adcRegisters.mid(channel * sampleCount, sampleCount);
        sample.adcRaw.append(values);
        double sum = 0;
        bool valid = !values.isEmpty();
        for (quint16 value : values) {
            sum += value;
            valid = valid && value >= m_settings.adcMin
                && value <= m_settings.adcMax;
        }
        const double average = values.isEmpty() ? 0 : sum / values.size();
        sample.adcAverages.append(average);
        sample.adcVoltages.append(average * m_settings.adcScale);
        sample.adcValid.append(valid);
        sample.valid = sample.valid && valid;
    }
    if (m_settings.adcStatusRegister
        && adcRegisters.size() >= channelCount * sampleCount + 1) {
        sample.statusWord = adcRegisters.last();
    }
    return sample;
}

QByteArray MonitorController::transact(const QByteArray &request)
{
    m_channel->resetInputBuffer();
    if (m_settings.diagnosticFrames) {
        emit rawFrame(QStringLiteral("TX"), request);
    }
    if (m_channel->write(request) != request.size()) {
        throw ModbusError(QStringLiteral("串口写入不完整"));
    }
    sleepInterruptible(boundedTimeout(std::max(0, m_settings.turnaroundMs)),
                       m_abortIo);
    if (m_abortIo.load()) {
        throw ModbusError(QStringLiteral("操作已停止"));
    }
    const int timeout =
        boundedTimeout(std::clamp(m_settings.timeoutMs, 50, 60000));
    if (timeout <= 0) {
        throw ModbusError(
            QStringLiteral("安全关闭输出的时间预算已用尽，未确认全部输出"));
    }
    const QByteArray head = readExact(*m_channel, 3, timeout, m_abortIo);
    if (m_abortIo.load()) {
        throw ModbusError(QStringLiteral("操作已停止"));
    }
    if (head.size() < 3 || responseLengthFromHead(head, request) < 0) {
        throw ModbusError(QStringLiteral("无响应或响应不足 3 字节"));
    }
    const int expected = responseLengthFromHead(head, request);
    QByteArray response = head;
    response.append(readExact(*m_channel, expected - head.size(),
                              std::max(50, timeout - m_settings.turnaroundMs),
                              m_abortIo));
    if (m_abortIo.load()) {
        throw ModbusError(QStringLiteral("操作已停止"));
    }
    if (response.size() != expected) {
        throw ModbusError(
            QStringLiteral("响应不完整：期望 %1 字节，收到 %2 字节")
                .arg(expected)
                .arg(response.size()));
    }
    if (m_settings.diagnosticFrames) {
        emit rawFrame(QStringLiteral("RX"), response);
    }
    return response;
}

QVector<quint16> MonitorController::readRegistersWithRetries(
    const QByteArray &request,
    const QString &label,
    int count,
    int function)
{
    QString lastError;
    for (int attempt = 0; attempt <= m_settings.retryCount; ++attempt) {
        try {
            return parseRegisterResponse(transact(request), count,
                                         m_settings.slave, function);
        } catch (const std::exception &error) {
            lastError = QString::fromUtf8(error.what());
            if (attempt < m_settings.retryCount
                && shouldReport(QStringLiteral("retry:") + label,
                                QDateTime::currentMSecsSinceEpoch(),
                                kRetryReportIntervalMs)) {
                emitEvent(QStringLiteral("communication"), QStringLiteral("warning"),
                          QStringLiteral("%1第 %2 次失败：%3；准备重试")
                              .arg(label).arg(attempt + 1).arg(lastError));
            }
        }
    }
    throw ModbusError(lastError);
}

QVector<bool> MonitorController::readBitsWithRetries(
    const QByteArray &request,
    const QString &label,
    int count,
    int function)
{
    QString lastError;
    for (int attempt = 0; attempt <= m_settings.retryCount; ++attempt) {
        try {
            return parseBitResponse(transact(request), count,
                                    m_settings.slave, function);
        } catch (const std::exception &error) {
            lastError = QString::fromUtf8(error.what());
            if (attempt < m_settings.retryCount
                && shouldReport(QStringLiteral("retry:") + label,
                                QDateTime::currentMSecsSinceEpoch(),
                                kRetryReportIntervalMs)) {
                emitEvent(QStringLiteral("communication"), QStringLiteral("warning"),
                          QStringLiteral("%1第 %2 次失败：%3；准备重试")
                              .arg(label).arg(attempt + 1).arg(lastError));
            }
        }
    }
    throw ModbusError(lastError);
}

bool MonitorController::writeOne(int address, bool state, const QString &source)
{
    if (!m_channel) {
        return false;
    }
    try {
        const QByteArray request = writeSingleCoil(m_settings.slave, address, state);
        const QByteArray response = transact(request);
        parseWriteSingleCoilResponse(request, response, m_settings.slave);
        if (source != QStringLiteral("规则")) {
            emitEvent(QStringLiteral("command"), QStringLiteral("info"),
                      QStringLiteral("%1：线圈 %2 写入 %3 并确认")
                          .arg(source)
                          .arg(address)
                          .arg(state ? QStringLiteral("ON")
                                     : QStringLiteral("OFF")));
        }
        return true;
    } catch (const std::exception &error) {
        // 规则写入会按采集周期重试、重连时的安全初始化也会逐路重试，
        // 这些失败事件必须限流，否则设备不应答时每天会写进上万条记录；
        // 人工写入由用户逐次触发，保持逐条上报。
        const bool userInitiated = source.startsWith(QStringLiteral("人工"));
        if (userInitiated
            || shouldReport(QStringLiteral("write-fail:") + source,
                            QDateTime::currentMSecsSinceEpoch(),
                            kFailureReportIntervalMs)) {
            emitEvent(QStringLiteral("command"), QStringLiteral("error"),
                      QStringLiteral("%1：写入失败：%2")
                          .arg(source, QString::fromUtf8(error.what())));
        }
        return false;
    }
}

void MonitorController::executeActions(const QVector<ControlAction> &actions,
                                       const QString &source)
{
    bool success = true;
    for (const ControlAction &action : actions) {
        if (m_stopping.load()) {
            success = false;
            break;
        }
        const bool written = writeOne(action.address, action.state, source);
        if (written && source != QStringLiteral("规则")
            && m_ruleEngine.ownedOutputs().contains(action.address)) {
            m_ruleEngine.noteManualWrite(action.address);
            emitEvent(
                QStringLiteral("rule"), QStringLiteral("warning"),
                QStringLiteral("人工控制覆盖了规则占用的输出 %1，"
                               "下一次采集将重新确认规则状态")
                    .arg(action.address));
        }
        success = written && success;
    }
    emit commandResult(source, success,
                       success ? QStringLiteral("控制命令完成")
                               : QStringLiteral("部分控制命令失败"));
}

bool MonitorController::releaseOwnedOutputs(const QString &reason,
                                            bool forceOff)
{
    const QHash<int, bool> outputs = m_ruleEngine.ownedOutputs();
    bool success = true;
    for (auto it = outputs.cbegin(); it != outputs.cend(); ++it) {
        if (m_stopping.load() || !m_channel) {
            return false;
        }
        success = writeOne(it.key(),
                           forceOff ? false : it.value(),
                           reason) && success;
    }
    if (!success) {
        m_safetyReleaseUnconfirmed = true;
        if (!m_hasSafetySettings) {
            m_safetySettings = m_settings;
            m_hasSafetySettings = true;
        }
    } else if (!outputs.isEmpty()) {
        m_safetyReleaseUnconfirmed = false;
        m_hasSafetySettings = false;
    }
    return success;
}

void MonitorController::emitEvent(const QString &category,
                                  const QString &level,
                                  const QString &message)
{
    Event event;
    event.deviceId = m_settings.deviceId();
    event.timestamp = timestampNow();
    event.category = category;
    event.level = level;
    event.message = message;
    emit eventOccurred(event);
}

void MonitorController::transition(const QString &state, const QString &message)
{
    emit statusChanged(state, message);
}

void MonitorController::closeChannel()
{
    if (m_channel) {
        m_channel->close();
        m_channel.reset();
    }
}

int MonitorController::reconnectDelay(int index) const
{
    if (m_settings.reconnectDelaysMs.isEmpty()) {
        return 2000;
    }
    return std::max(100, m_settings.reconnectDelaysMs.at(
        std::clamp(index, 0,
                   static_cast<int>(m_settings.reconnectDelaysMs.size() - 1))));
}

int MonitorController::boundedTimeout(int timeoutMs) const
{
    if (m_ioDeadline <= 0) {
        return timeoutMs;
    }
    const qint64 remaining = m_ioDeadline - QDateTime::currentMSecsSinceEpoch();
    if (remaining <= 0) {
        return 0;
    }
    return static_cast<int>(std::min<qint64>(timeoutMs, remaining));
}

bool MonitorController::shouldReport(const QString &key,
                                     qint64 nowMs,
                                     int intervalMs)
{
    if (m_reportTimes.size() > 128) {
        m_reportTimes.clear();
    }
    const auto it = m_reportTimes.constFind(key);
    if (it != m_reportTimes.cend() && nowMs - it.value() < intervalMs) {
        return false;
    }
    m_reportTimes.insert(key, nowMs);
    return true;
}

bool MonitorController::allOff()
{
    QVector<ControlAction> actions;
    if (!m_settings.controlOnlyMode) {
        for (int index = 0; index < m_settings.commandCount; ++index) {
            actions.append({
                m_settings.commandAddress + index,
                false,
                QStringLiteral("命令%1").arg(index + 1),
            });
        }
    }
    for (int index = 0; index < m_settings.directOutputCount; ++index) {
        actions.append({
            m_settings.directOutputAddress + index,
            false,
            QStringLiteral("直接输出%1").arg(index + 1),
        });
    }
    bool success = true;
    for (const ControlAction &action : actions) {
        if (m_stopping.load()) {
            success = false;
            break;
        }
        success = writeOne(action.address, action.state,
                           QStringLiteral("安全初始化")) && success;
    }
    return success;
}

} // namespace monitor

#include "core/storageworker.h"

#include <utility>

namespace monitor {

namespace {

// 采样/事件先缓冲再批量落库：既减少事务次数，也让同一时刻的多条记录
// 合并成一次 CSV 追加。
constexpr int kFlushIntervalMs = 300;
constexpr int kMaxBufferedSamples = 500;
constexpr int kMaxBufferedEvents = 500;

} // namespace

StorageWorker::StorageWorker(QString baseDir, QObject *parent)
    : QObject(parent)
    , m_baseDir(std::move(baseDir))
{
}

StorageWorker::~StorageWorker() = default;

void StorageWorker::start()
{
    // 定时器在存储线程创建，与 Storage 一样只属于这个线程。
    m_flushTimer = new QTimer(this);
    m_flushTimer->setSingleShot(true);
    m_flushTimer->setInterval(kFlushIntervalMs);
    connect(m_flushTimer, &QTimer::timeout, this, &StorageWorker::flush);

    m_storage = std::make_unique<Storage>(m_baseDir);
    if (!m_storage->isOpen()) {
        const QString message =
            QStringLiteral("无法打开 SQLite 数据库：%1")
                .arg(m_storage->errorString());
        m_storage.reset();
        emit storageReady(false, message);
        return;
    }
    emit storageReady(true, QString());
}

void StorageWorker::submitSample(const Sample &sample)
{
    m_samples.append(sample);
    if (m_samples.size() >= kMaxBufferedSamples) {
        flush();
        return;
    }
    scheduleFlush();
}

void StorageWorker::submitEvent(const Event &event)
{
    m_events.append(event);
    if (m_events.size() >= kMaxBufferedEvents) {
        flush();
        return;
    }
    scheduleFlush();
}

void StorageWorker::scheduleFlush()
{
    if (m_flushTimer && !m_flushTimer->isActive()) {
        m_flushTimer->start();
    }
}

void StorageWorker::flush()
{
    if (m_flushTimer && m_flushTimer->isActive()) {
        m_flushTimer->stop();
    }
    if (!m_storage) {
        if (!m_samples.isEmpty() || !m_events.isEmpty()) {
            m_droppedSamples += m_samples.size();
            m_droppedEvents += m_events.size();
            reportProblem(QStringLiteral("error"), QStringLiteral("存储"),
                          QStringLiteral("数据库未打开，已丢弃 %1 条采样、%2 条事件")
                              .arg(m_droppedSamples)
                              .arg(m_droppedEvents));
            m_samples.clear();
            m_events.clear();
        }
        return;
    }

    bool clean = true;
    if (!m_samples.isEmpty()) {
        const QVector<Sample> samples = m_samples;
        m_samples.clear();
        QString error;
        if (!m_storage->addSamples(samples, &error)) {
            m_droppedSamples += samples.size();
            reportProblem(QStringLiteral("error"), QStringLiteral("采样"),
                          QStringLiteral("%1（本次 %2 条未写入，累计丢弃 %3 条）")
                              .arg(error)
                              .arg(samples.size())
                              .arg(m_droppedSamples));
            clean = false;
        } else if (!error.isEmpty()) {
            reportProblem(QStringLiteral("warning"), QStringLiteral("采样"), error);
            clean = false;
        }
    }
    if (!m_events.isEmpty()) {
        const QVector<Event> events = m_events;
        m_events.clear();
        QString error;
        if (!m_storage->addEvents(events, &error)) {
            m_droppedEvents += events.size();
            reportProblem(QStringLiteral("error"), QStringLiteral("事件"),
                          QStringLiteral("%1（本次 %2 条未写入，累计丢弃 %3 条）")
                              .arg(error)
                              .arg(events.size())
                              .arg(m_droppedEvents));
            clean = false;
        } else if (!error.isEmpty()) {
            reportProblem(QStringLiteral("warning"), QStringLiteral("事件"), error);
            clean = false;
        }
    }
    if (clean) {
        // 恢复正常后允许下一次同类异常再次上报。
        m_lastProblem.clear();
    }
}

void StorageWorker::requestRecords(const QString &day,
                                   const QString &deviceId,
                                   int limit)
{
    if (!m_storage) {
        reportProblem(QStringLiteral("error"), QStringLiteral("查询"),
                      QStringLiteral("数据库未打开，无法读取历史记录"));
        emit recordsReady({}, {}, {});
        return;
    }
    QString error;
    const QVector<DataRow> rows = m_storage->queryData(day, deviceId, limit, &error);
    if (!error.isEmpty()) {
        reportProblem(QStringLiteral("warning"), QStringLiteral("查询"), error);
    }
    QString eventError;
    const QVector<EventRow> events =
        m_storage->queryEvents(day, deviceId, limit, &eventError);
    if (!eventError.isEmpty()) {
        reportProblem(QStringLiteral("warning"), QStringLiteral("查询"), eventError);
    }
    QString deviceError;
    const QStringList devices = m_storage->listDevices(&deviceError);
    if (!deviceError.isEmpty()) {
        reportProblem(QStringLiteral("warning"), QStringLiteral("查询"), deviceError);
    }
    emit recordsReady(rows, events, devices);
}

void StorageWorker::requestExport(bool events,
                                  const QString &path,
                                  const QString &day,
                                  const QString &deviceId)
{
    if (!m_storage) {
        emit exportFinished(false, 0, path, QStringLiteral("数据库未打开"));
        return;
    }
    // 导出前先落盘，保证包含最新的缓冲记录。
    flush();
    QString error;
    const int rows = events
        ? m_storage->exportEvents(path, day, deviceId, &error)
        : m_storage->exportData(path, day, deviceId, &error);
    emit exportFinished(rows >= 0, rows, path, error);
}

void StorageWorker::runRetention(int days)
{
    if (!m_storage) {
        emit retentionFinished(0, QString(),
                               QStringLiteral("数据库未打开，未执行清理"));
        return;
    }
    flush();
    QString error;
    QString warning;
    const int removed = m_storage->purgeOlderThan(days, &error, &warning);
    emit retentionFinished(removed, warning, error);
}

void StorageWorker::shutdown()
{
    if (m_flushTimer) {
        m_flushTimer->stop();
    }
    flush();
    m_samples.clear();
    m_events.clear();
    m_storage.reset();
}

void StorageWorker::reportProblem(const QString &level,
                                  const QString &context,
                                  const QString &error)
{
    if (error.isEmpty()) {
        return;
    }
    const QString message = QStringLiteral("%1：%2").arg(context, error);
    if (message == m_lastProblem) {
        return;
    }
    m_lastProblem = message;
    emit storageProblem(level, message);
}

} // namespace monitor

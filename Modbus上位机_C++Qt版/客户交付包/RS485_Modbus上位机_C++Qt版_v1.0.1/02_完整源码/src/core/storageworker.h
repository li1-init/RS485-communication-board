#pragma once

#include "core/storage.h"

#include <QObject>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QVector>

#include <memory>

namespace monitor {

// 把 SQLite / CSV 的读写集中到一个专属线程：
//  - 只建立一次连接、只建一次表，避免每条记录都 addDatabase + 建表；
//  - 采样/事件写入与 CSV 追加天然串行，不会并发写同一天的文件；
//  - 历史查询、导出、清理不再占用 GUI 线程。
// 用法：new StorageWorker(dir) → moveToThread(thread) → thread start 后调用 start()。
class StorageWorker : public QObject {
    Q_OBJECT

public:
    explicit StorageWorker(QString baseDir, QObject *parent = nullptr);
    ~StorageWorker() override;

public slots:
    // 必须在存储线程执行（thread start 之后通过队列连接投递）。
    void start();
    void submitSample(const monitor::Sample &sample);
    void submitEvent(const monitor::Event &event);
    void flush();
    void requestRecords(const QString &day, const QString &deviceId, int limit);
    void requestExport(bool events,
                       const QString &path,
                       const QString &day,
                       const QString &deviceId);
    void runRetention(int days);
    // 必须在关闭前用阻塞队列连接调用，保证缓冲区落盘。
    void shutdown();

signals:
    void storageReady(bool ok, const QString &message);
    // level: "error" / "warning"
    void storageProblem(const QString &level, const QString &message);
    void recordsReady(const QVector<monitor::DataRow> &rows,
                      const QVector<monitor::EventRow> &events,
                      const QStringList &devices);
    void exportFinished(bool ok,
                        int rows,
                        const QString &path,
                        const QString &error);
    void retentionFinished(int removed,
                           const QString &warning,
                           const QString &error);

private:
    void scheduleFlush();
    void reportProblem(const QString &level,
                       const QString &context,
                       const QString &error);

    QString m_baseDir;
    std::unique_ptr<Storage> m_storage;
    QTimer *m_flushTimer = nullptr;
    QVector<Sample> m_samples;
    QVector<Event> m_events;
    QString m_lastProblem;
    int m_droppedSamples = 0;
    int m_droppedEvents = 0;
};

} // namespace monitor

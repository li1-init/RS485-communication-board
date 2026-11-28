#pragma once

#include "core/storage.h"

#include <QElapsedTimer>
#include <QStringList>
#include <QVector>
#include <QWidget>

class QComboBox;
class QDateEdit;
class QLabel;
class QPushButton;
class QTableWidget;
class QTabWidget;
class QCheckBox;
class QTimer;

namespace ui {

// 历史记录页：只负责展示，查询/导出都通过信号交给存储线程执行，
// 避免在 GUI 线程上跑 SQLite 查询并一次性重建上万条表格项。
class RecordsPage : public QWidget {
    Q_OBJECT

public:
    explicit RecordsPage(QWidget *parent = nullptr);

    // 请求一次刷新（异步）；结果通过 setSnapshot() 回填。
    void refresh();
    void scheduleRefresh();
    void setSnapshot(const QVector<monitor::DataRow> &rows,
                     const QVector<monitor::EventRow> &events,
                     const QStringList &devices);
    void setExportResult(bool ok,
                         int rows,
                         const QString &path,
                         const QString &error);

signals:
    void refreshRequested(const QString &day, const QString &deviceId);
    void exportRequested(bool events,
                         const QString &path,
                         const QString &day,
                         const QString &deviceId);

private:
    QString currentDay() const;
    QString currentDevice() const;
    void exportCurrent();
    void populateData(const QVector<monitor::DataRow> &rows);
    void populateEvents(const QVector<monitor::EventRow> &events);
    void updateDevices(const QStringList &devices);

    QDateEdit *m_date = nullptr;
    QCheckBox *m_allDates = nullptr;
    QComboBox *m_devices = nullptr;
    QLabel *m_count = nullptr;
    QTabWidget *m_tabs = nullptr;
    QTableWidget *m_dataTable = nullptr;
    QTableWidget *m_eventTable = nullptr;
    QTimer *m_refreshTimer = nullptr;
    QPushButton *m_exportButton = nullptr;
    bool m_exportRunning = false;
    bool m_refreshPending = false;
    // 用于超时自愈：万一没有任何接收者回快照，也不会永久卡在“正在读取…”。
    QElapsedTimer m_refreshGuard;
};

} // namespace ui

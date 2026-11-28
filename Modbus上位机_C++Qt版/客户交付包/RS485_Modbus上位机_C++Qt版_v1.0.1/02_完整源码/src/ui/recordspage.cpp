#include "ui/recordspage.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDate>
#include <QDateEdit>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QScrollBar>
#include <QTabWidget>
#include <QTableWidget>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>

namespace ui {

namespace {
// 刷新请求没有收到任何回包时的自愈超时。
constexpr int kRefreshTimeoutMs = 15000;
} // namespace

RecordsPage::RecordsPage(QWidget *parent)
    : QWidget(parent)
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(12, 12, 12, 12);
    layout->setSpacing(9);
    auto *toolbar = new QHBoxLayout();
    toolbar->addWidget(new QLabel(QStringLiteral("日期"), this));
    m_date = new QDateEdit(QDate::currentDate(), this);
    m_date->setCalendarPopup(true);
    m_date->setDisplayFormat(QStringLiteral("yyyy-MM-dd"));
    m_date->setMinimumWidth(125);
    toolbar->addWidget(m_date);
    m_allDates = new QCheckBox(QStringLiteral("全部日期"), this);
    connect(m_allDates, &QCheckBox::toggled, this,
            [this](bool checked) {
                m_date->setDisabled(checked);
                scheduleRefresh();
            });
    toolbar->addWidget(m_allDates);
    toolbar->addSpacing(10);
    toolbar->addWidget(new QLabel(QStringLiteral("设备"), this));
    m_devices = new QComboBox(this);
    m_devices->setMinimumWidth(210);
    toolbar->addWidget(m_devices);
    auto *refreshButton = new QPushButton(QStringLiteral("刷新"), this);
    refreshButton->setProperty("role", QStringLiteral("primary"));
    connect(refreshButton, &QPushButton::clicked, this, &RecordsPage::refresh);
    toolbar->addWidget(refreshButton);
    m_exportButton = new QPushButton(QStringLiteral("导出当前页"), this);
    connect(m_exportButton, &QPushButton::clicked,
            this, &RecordsPage::exportCurrent);
    toolbar->addWidget(m_exportButton);
    toolbar->addStretch(1);
    m_count = new QLabel(QStringLiteral("尚无记录"), this);
    m_count->setObjectName(QStringLiteral("appSubtitle"));
    toolbar->addWidget(m_count);
    layout->addLayout(toolbar);

    m_tabs = new QTabWidget(this);
    m_dataTable = new QTableWidget(this);
    m_dataTable->setColumnCount(9);
    m_dataTable->setHorizontalHeaderLabels({
        QStringLiteral("时间"), QStringLiteral("设备"),
        QStringLiteral("ADC 平均值"), QStringLiteral("ADC 电压"),
        QStringLiteral("输入"), QStringLiteral("输出"),
        QStringLiteral("命令状态"), QStringLiteral("状态字"),
        QStringLiteral("有效"),
    });
    m_eventTable = new QTableWidget(this);
    m_eventTable->setColumnCount(5);
    m_eventTable->setHorizontalHeaderLabels({
        QStringLiteral("时间"), QStringLiteral("设备"),
        QStringLiteral("类别"), QStringLiteral("级别"),
        QStringLiteral("内容"),
    });
    for (QTableWidget *table : {m_dataTable, m_eventTable}) {
        table->setAlternatingRowColors(true);
        table->setSelectionBehavior(QAbstractItemView::SelectRows);
        table->setEditTriggers(QAbstractItemView::NoEditTriggers);
        table->setWordWrap(false);
        table->verticalHeader()->setVisible(false);
        table->horizontalHeader()->setStretchLastSection(true);
    }
    m_dataTable->horizontalHeader()->setSectionResizeMode(
        0, QHeaderView::ResizeToContents);
    m_dataTable->horizontalHeader()->setSectionResizeMode(
        1, QHeaderView::ResizeToContents);
    for (int column = 2; column < 9; ++column) {
        m_dataTable->horizontalHeader()->setSectionResizeMode(
            column, QHeaderView::Stretch);
    }
    m_eventTable->horizontalHeader()->setSectionResizeMode(
        0, QHeaderView::ResizeToContents);
    m_eventTable->horizontalHeader()->setSectionResizeMode(
        1, QHeaderView::ResizeToContents);
    m_eventTable->horizontalHeader()->setSectionResizeMode(
        2, QHeaderView::ResizeToContents);
    m_eventTable->horizontalHeader()->setSectionResizeMode(
        3, QHeaderView::ResizeToContents);

    m_tabs->addTab(m_dataTable, QStringLiteral("采样记录"));
    m_tabs->addTab(m_eventTable, QStringLiteral("事件记录"));
    layout->addWidget(m_tabs, 1);

    // 筛选条件变化自动刷新，不再要求用户额外点“刷新”。
    connect(m_date, &QDateEdit::dateChanged, this,
            [this](const QDate &) { scheduleRefresh(); });
    connect(m_devices, &QComboBox::currentIndexChanged, this,
            [this](int) { scheduleRefresh(); });

    m_refreshTimer = new QTimer(this);
    m_refreshTimer->setSingleShot(true);
    m_refreshTimer->setInterval(10000);
    connect(m_refreshTimer, &QTimer::timeout, this, &RecordsPage::refresh);
    // 必须等 MainWindow 接上 refreshRequested 之后再发首次请求：
    // 构造函数里直接 refresh() 会因为没有接收者而把 m_refreshPending
    // 永久置位，页面就一直停在“正在读取…”。延后到事件循环第一轮即可。
    QTimer::singleShot(0, this, &RecordsPage::refresh);
}

QString RecordsPage::currentDay() const
{
    return m_allDates->isChecked()
        ? QString()
        : m_date->date().toString(QStringLiteral("yyyy-MM-dd"));
}

QString RecordsPage::currentDevice() const
{
    return m_devices->currentData().toString();
}

void RecordsPage::refresh()
{
    // 正常情况下 setSnapshot() 会复位 m_refreshPending。若请求发出后迟迟没有
    // 任何接收者（例如存储线程已退出、页面尚未接线），超过 15 秒允许重新请求，
    // 避免页面永久停在“正在读取…”。
    if (m_refreshPending && m_refreshGuard.isValid()
        && m_refreshGuard.elapsed() < kRefreshTimeoutMs) {
        return;
    }
    m_refreshPending = true;
    m_refreshGuard.restart();
    m_count->setText(QStringLiteral("正在读取…"));
    emit refreshRequested(currentDay(), currentDevice());
}

void RecordsPage::scheduleRefresh()
{
    if (isVisible() && m_refreshTimer && !m_refreshTimer->isActive()) {
        m_refreshTimer->start();
    }
}

void RecordsPage::setSnapshot(const QVector<monitor::DataRow> &rows,
                              const QVector<monitor::EventRow> &events,
                              const QStringList &devices)
{
    populateData(rows);
    populateEvents(events);
    updateDevices(devices);
    m_count->setText(QStringLiteral("采样 %1 条 · 事件 %2 条")
                         .arg(rows.size())
                         .arg(events.size()));
    m_refreshPending = false;
}

void RecordsPage::populateData(const QVector<monitor::DataRow> &rows)
{
    // 刷新前记住滚动位置与选中行：表格按 id 倒序，行号不变而内容会整体位移。
    const int scroll = m_dataTable->verticalScrollBar()->value();
    const int selected = m_dataTable->currentRow();
    m_dataTable->setUpdatesEnabled(false);
    m_dataTable->setRowCount(rows.size());
    for (int row = 0; row < rows.size(); ++row) {
        const auto &item = rows.at(row);
        const QStringList values{
            item.timestamp,
            item.deviceId,
            monitor::compactArray(item.adcAverages),
            monitor::compactArray(item.adcVoltages),
            monitor::compactArray(item.inputs),
            monitor::compactArray(item.outputs),
            monitor::compactArray(item.commandStates),
            item.statusWord < 0 ? QStringLiteral("--")
                : QStringLiteral("0x%1").arg(item.statusWord, 4, 16, QLatin1Char('0')),
            item.valid ? QStringLiteral("是") : QStringLiteral("否"),
        };
        for (int column = 0; column < values.size(); ++column) {
            // 复用已有单元格，避免每次刷新都重建上万个 QTableWidgetItem。
            QTableWidgetItem *cell = m_dataTable->item(row, column);
            if (!cell) {
                cell = new QTableWidgetItem();
                cell->setTextAlignment(Qt::AlignCenter);
                m_dataTable->setItem(row, column, cell);
            }
            cell->setText(values.at(column));
        }
    }
    m_dataTable->setUpdatesEnabled(true);
    m_dataTable->verticalScrollBar()->setValue(
        std::min(scroll, m_dataTable->verticalScrollBar()->maximum()));
    if (selected >= 0 && selected < rows.size()) {
        m_dataTable->selectRow(selected);
    }
}

void RecordsPage::populateEvents(const QVector<monitor::EventRow> &rows)
{
    const int scroll = m_eventTable->verticalScrollBar()->value();
    const int selected = m_eventTable->currentRow();
    m_eventTable->setUpdatesEnabled(false);
    m_eventTable->setRowCount(rows.size());
    for (int row = 0; row < rows.size(); ++row) {
        const auto &event = rows.at(row);
        const QStringList values{
            event.timestamp, event.deviceId, event.category,
            event.level, event.message,
        };
        for (int column = 0; column < values.size(); ++column) {
            QTableWidgetItem *cell = m_eventTable->item(row, column);
            if (!cell) {
                cell = new QTableWidgetItem();
                cell->setTextAlignment(
                    column == 4 ? Qt::AlignLeft | Qt::AlignVCenter
                                : Qt::AlignCenter);
                m_eventTable->setItem(row, column, cell);
            }
            cell->setText(values.at(column));
        }
    }
    m_eventTable->setUpdatesEnabled(true);
    m_eventTable->verticalScrollBar()->setValue(
        std::min(scroll, m_eventTable->verticalScrollBar()->maximum()));
    if (selected >= 0 && selected < rows.size()) {
        m_eventTable->selectRow(selected);
    }
}

void RecordsPage::updateDevices(const QStringList &devices)
{
    const QString current = currentDevice();
    m_devices->blockSignals(true);
    m_devices->clear();
    m_devices->addItem(QStringLiteral("全部设备"), QString());
    for (const QString &device : devices) {
        m_devices->addItem(device, device);
    }
    const int index = m_devices->findData(current);
    m_devices->setCurrentIndex(index >= 0 ? index : 0);
    m_devices->blockSignals(false);
}

void RecordsPage::exportCurrent()
{
    if (m_exportRunning) {
        return;
    }
    const bool data = m_tabs->currentIndex() == 0;
    const QString suffix = data ? QStringLiteral("采样记录")
                                : QStringLiteral("事件记录");
    const QString suggested = QStringLiteral("%1-%2.csv")
        .arg(suffix, currentDay().isEmpty() ? QStringLiteral("全部")
                                           : currentDay());
    const QString path = QFileDialog::getSaveFileName(
        this, QStringLiteral("导出%1").arg(suffix), suggested,
        QStringLiteral("CSV 文件 (*.csv)"));
    if (path.isEmpty()) {
        return;
    }
    m_exportRunning = true;
    m_exportButton->setEnabled(false);
    m_count->setText(QStringLiteral("正在导出…"));
    emit exportRequested(data, path, currentDay(), currentDevice());
}

void RecordsPage::setExportResult(bool ok,
                                  int rows,
                                  const QString &path,
                                  const QString &error)
{
    m_exportRunning = false;
    m_exportButton->setEnabled(true);
    if (!ok) {
        m_count->setText(QStringLiteral("导出失败"));
        QMessageBox::critical(this, QStringLiteral("导出失败"), error);
        return;
    }
    m_count->setText(QStringLiteral("导出完成"));
    QMessageBox::information(this, QStringLiteral("导出完成"),
                             QStringLiteral("已导出 %1 条记录。\n%2")
                                 .arg(rows)
                                 .arg(path));
}

} // namespace ui

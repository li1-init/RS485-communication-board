#include "ui/rulespage.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QSpinBox>
#include <QTableWidget>
#include <QVBoxLayout>

namespace ui {

namespace {

// 界面上的通道序号统一按 1 起显示（命令1..命令N、直接输出1..N），
// 但 monitor::Rule::targetIndex 在存储与规则引擎中仍是 0 基，因此
// 对话框载入时 +1、保存时 -1，数据库语义保持不变。
int targetIndexMaximum(const QString &targetType,
                       const monitor::Settings &settings)
{
    const int count = targetType == QStringLiteral("direct")
        ? settings.directOutputCount
        : settings.commandCount;
    return qMax(1, count);
}

} // namespace

class RuleDialog : public QDialog {
public:
    explicit RuleDialog(const monitor::Rule &rule,
                        const monitor::Settings &settings,
                        QWidget *parent = nullptr)
        : QDialog(parent)
        , m_original(rule)
    {
        setWindowTitle(rule.id > 0 ? QStringLiteral("编辑规则")
                                   : QStringLiteral("新增规则"));
        setMinimumWidth(460);
        auto *layout = new QVBoxLayout(this);
        auto *form = new QFormLayout();
        m_name = new QLineEdit(rule.name, this);
        form->addRow(QStringLiteral("规则名称"), m_name);
        m_enabled = new QCheckBox(QStringLiteral("启用此规则"), this);
        m_enabled->setChecked(rule.enabled);
        form->addRow(QString(), m_enabled);
        m_channel = new QSpinBox(this);
        m_channel->setRange(1, qMax(1, settings.adcChannelCount));
        m_channel->setValue(rule.channel);
        form->addRow(QStringLiteral("AD 通道"), m_channel);
        m_direction = new QComboBox(this);
        m_direction->addItem(QStringLiteral("高于或等于阈值"),
                             QStringLiteral("above"));
        m_direction->addItem(QStringLiteral("低于或等于阈值"),
                             QStringLiteral("below"));
        m_direction->setCurrentIndex(
            qMax(0, m_direction->findData(rule.direction)));
        form->addRow(QStringLiteral("触发方向"), m_direction);
        m_threshold = new QDoubleSpinBox(this);
        m_threshold->setRange(-1000000, 1000000);
        m_threshold->setDecimals(2);
        m_threshold->setValue(rule.threshold);
        form->addRow(QStringLiteral("阈值"), m_threshold);
        m_hysteresis = new QDoubleSpinBox(this);
        m_hysteresis->setRange(0, 1000000);
        m_hysteresis->setDecimals(2);
        m_hysteresis->setValue(rule.hysteresis);
        form->addRow(QStringLiteral("回差"), m_hysteresis);
        m_duration = new QSpinBox(this);
        m_duration->setRange(0, 86400000);
        m_duration->setSuffix(QStringLiteral(" ms"));
        m_duration->setValue(rule.durationMs);
        form->addRow(QStringLiteral("持续时间"), m_duration);
        m_targetType = new QComboBox(this);
        m_targetType->addItem(QStringLiteral("命令线圈"),
                              QStringLiteral("command"));
        m_targetType->addItem(QStringLiteral("直接输出"),
                              QStringLiteral("direct"));
        // 存量数据若含未知取值，回退到首项，避免 ruleResult() 写回空字符串。
        m_targetType->setCurrentIndex(
            qMax(0, m_targetType->findData(rule.targetType)));
        form->addRow(QStringLiteral("目标类型"), m_targetType);
        m_targetIndex = new QSpinBox(this);
        m_targetIndex->setRange(1, targetIndexMaximum(rule.targetType, settings));
        m_targetIndex->setValue(rule.targetIndex + 1);
        form->addRow(QStringLiteral("目标通道序号（1 起）"), m_targetIndex);
        m_triggerState = new QCheckBox(QStringLiteral("触发时写入 ON"), this);
        m_triggerState->setChecked(rule.triggerState);
        form->addRow(QString(), m_triggerState);
        m_autoRelease = new QCheckBox(QStringLiteral("条件恢复后自动写 OFF"), this);
        m_autoRelease->setChecked(rule.autoRelease);
        form->addRow(QString(), m_autoRelease);
        layout->addLayout(form);
        auto *buttons = new QDialogButtonBox(
            QDialogButtonBox::Save | QDialogButtonBox::Cancel, this);
        connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
        connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
        layout->addWidget(buttons);
        connect(m_targetType, &QComboBox::currentIndexChanged, this,
                [this, settings] {
                    m_targetIndex->setMaximum(targetIndexMaximum(
                        m_targetType->currentData().toString(), settings));
                });
    }

    // 命名为 ruleResult()，避免隐藏 QDialog::result()。
    monitor::Rule ruleResult() const
    {
        monitor::Rule rule = m_original;
        rule.name = m_name->text().trimmed();
        rule.enabled = m_enabled->isChecked();
        rule.channel = m_channel->value();
        rule.direction = m_direction->currentData().toString();
        rule.threshold = m_threshold->value();
        rule.hysteresis = m_hysteresis->value();
        rule.durationMs = m_duration->value();
        rule.targetType = m_targetType->currentData().toString();
        rule.targetIndex = m_targetIndex->value() - 1;
        rule.triggerState = m_triggerState->isChecked();
        rule.autoRelease = m_autoRelease->isChecked();
        return rule;
    }

private:
    monitor::Rule m_original;
    QLineEdit *m_name = nullptr;
    QCheckBox *m_enabled = nullptr;
    QSpinBox *m_channel = nullptr;
    QComboBox *m_direction = nullptr;
    QDoubleSpinBox *m_threshold = nullptr;
    QDoubleSpinBox *m_hysteresis = nullptr;
    QSpinBox *m_duration = nullptr;
    QComboBox *m_targetType = nullptr;
    QSpinBox *m_targetIndex = nullptr;
    QCheckBox *m_triggerState = nullptr;
    QCheckBox *m_autoRelease = nullptr;
};

RulesPage::RulesPage(monitor::Storage *storage,
                     const monitor::Settings &settings,
                     QWidget *parent)
    : QWidget(parent)
    , m_storage(storage)
    , m_settings(settings)
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(12, 12, 12, 12);
    layout->setSpacing(9);
    auto *toolbar = new QHBoxLayout();
    m_autoEnabled = new QCheckBox(QStringLiteral("启用自动规则"), this);
    m_autoEnabled->setChecked(settings.autoRulesEnabled);
    connect(m_autoEnabled, &QCheckBox::toggled, this,
            &RulesPage::autoEnabledChanged);
    toolbar->addWidget(m_autoEnabled);
    auto *add = new QPushButton(QStringLiteral("新增规则"), this);
    add->setProperty("role", QStringLiteral("primary"));
    connect(add, &QPushButton::clicked, this, &RulesPage::addRule);
    toolbar->addWidget(add);
    auto *edit = new QPushButton(QStringLiteral("编辑"), this);
    connect(edit, &QPushButton::clicked, this, &RulesPage::editSelectedRule);
    toolbar->addWidget(edit);
    auto *toggle = new QPushButton(QStringLiteral("启用 / 停用"), this);
    connect(toggle, &QPushButton::clicked, this, &RulesPage::toggleSelectedRule);
    toolbar->addWidget(toggle);
    auto *remove = new QPushButton(QStringLiteral("删除"), this);
    remove->setProperty("role", QStringLiteral("danger"));
    connect(remove, &QPushButton::clicked, this, &RulesPage::deleteSelectedRule);
    toolbar->addWidget(remove);
    toolbar->addStretch(1);
    auto *note = new QLabel(
        QStringLiteral("规则仅在设备在线、数据有效且通道有效时执行；写入失败不会自动重试。"),
        this);
    note->setObjectName(QStringLiteral("appSubtitle"));
    toolbar->addWidget(note);
    layout->addLayout(toolbar);

    m_table = new QTableWidget(this);
    m_table->setColumnCount(12);
    m_table->setHorizontalHeaderLabels({
        QStringLiteral("编号"), QStringLiteral("规则名称"),
        QStringLiteral("AD 通道"), QStringLiteral("触发方向"),
        QStringLiteral("阈值"), QStringLiteral("回差"),
        QStringLiteral("持续时间"), QStringLiteral("目标类型"),
        QStringLiteral("目标（1 起）"), QStringLiteral("触发状态"),
        QStringLiteral("复位"), QStringLiteral("规则状态"),
    });
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->verticalHeader()->setVisible(false);
    m_table->horizontalHeader()->setStretchLastSection(true);
    m_table->setAlternatingRowColors(true);
    connect(m_table, &QTableWidget::cellDoubleClicked, this,
            [this](int, int) { editSelectedRule(); });
    layout->addWidget(m_table, 1);
    m_rules = m_storage->listRules();
    refreshTable();
}

void RulesPage::setSettings(const monitor::Settings &settings)
{
    m_settings = settings;
}

void RulesPage::setAutoRulesEnabled(bool enabled)
{
    m_autoEnabled->blockSignals(true);
    m_autoEnabled->setChecked(enabled);
    m_autoEnabled->blockSignals(false);
}

bool RulesPage::restoreRules(const QVector<monitor::Rule> &rules)
{
    QString error;
    if (!m_storage->replaceRules(rules, &error)) {
        showError(error);
        return false;
    }
    m_states.clear();
    m_rules = m_storage->listRules();
    refreshTable();
    return true;
}

void RulesPage::refreshTable()
{
    m_rules = m_storage->listRules();
    m_table->setRowCount(m_rules.size());
    for (int row = 0; row < m_rules.size(); ++row) {
        const monitor::Rule &rule = m_rules.at(row);
        const auto states = m_states.value(rule.id);
        const QStringList values{
            QString::number(rule.id), rule.name,
            QString::number(rule.channel),
            rule.direction == QStringLiteral("below")
                ? QStringLiteral("低") : QStringLiteral("高"),
            QString::number(rule.threshold, 'f', 2),
            QString::number(rule.hysteresis, 'f', 2),
            QStringLiteral("%1 ms").arg(rule.durationMs),
            rule.targetType == QStringLiteral("direct")
                ? QStringLiteral("直接输出") : QStringLiteral("命令"),
            // 表格按 1 起显示目标通道（存储仍是 0 基 targetIndex）。
            QString::number(rule.targetIndex + 1),
            rule.triggerState ? QStringLiteral("ON") : QStringLiteral("OFF"),
            rule.autoRelease ? QStringLiteral("自动") : QStringLiteral("手动"),
            // 还没收到规则评估结果时不要留空白单元格。
            rule.enabled
                ? (states.label.isEmpty() ? QStringLiteral("等待") : states.label)
                : QStringLiteral("停用"),
        };
        for (int col = 0; col < values.size(); ++col) {
            auto *item = new QTableWidgetItem(values.at(col));
            item->setTextAlignment(Qt::AlignCenter);
            m_table->setItem(row, col, item);
        }
    }
}

void RulesPage::addRule()
{
    monitor::Rule rule;
    rule.name = QStringLiteral("新规则");
    RuleDialog dialog(rule, m_settings, this);
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }
    applyRuleDialog(dialog.ruleResult());
}

void RulesPage::editSelectedRule()
{
    const int id = selectedRuleId();
    if (id <= 0) {
        QMessageBox::information(this, QStringLiteral("选择规则"),
                                 QStringLiteral("请先选择一条规则。"));
        return;
    }
    const int row = rowForRule(id);
    if (row < 0 || row >= m_rules.size()) {
        QMessageBox::warning(this, QStringLiteral("规则不存在"),
                             QStringLiteral("选中的规则已不存在，列表已刷新。"));
        refreshTable();
        return;
    }
    RuleDialog dialog(m_rules.at(row), m_settings, this);
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }
    applyRuleDialog(dialog.ruleResult());
}

void RulesPage::toggleSelectedRule()
{
    const int id = selectedRuleId();
    if (id <= 0) {
        return;
    }
    const int row = rowForRule(id);
    if (row < 0 || row >= m_rules.size()) {
        refreshTable();
        return;
    }
    monitor::Rule rule = m_rules.at(row);
    rule.enabled = !rule.enabled;
    applyRuleDialog(rule);
}

void RulesPage::deleteSelectedRule()
{
    const int id = selectedRuleId();
    if (id <= 0) {
        return;
    }
    if (QMessageBox::question(
            this, QStringLiteral("删除规则"),
            QStringLiteral("确定删除选中的规则吗？此操作不可撤销。"))
        != QMessageBox::Yes) {
        return;
    }
    QString error;
    if (!m_storage->deleteRule(id, &error)) {
        showError(error);
        return;
    }
    saveAndRefresh();
}

void RulesPage::applyRuleDialog(monitor::Rule rule)
{
    if (rule.name.isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("规则无效"),
                             QStringLiteral("规则名称不能为空。"));
        return;
    }
    QString error;
    if (m_storage->saveRule(rule, &error) <= 0) {
        showError(error);
        return;
    }
    saveAndRefresh();
}

void RulesPage::saveAndRefresh()
{
    m_rules = m_storage->listRules();
    refreshTable();
    emit rulesChanged(m_rules);
}

int RulesPage::selectedRuleId() const
{
    const auto selected = m_table->selectionModel()->selectedRows();
    if (selected.isEmpty()) {
        return 0;
    }
    const QTableWidgetItem *item = m_table->item(selected.first().row(), 0);
    return item ? item->text().toInt() : 0;
}

int RulesPage::rowForRule(int id) const
{
    for (int row = 0; row < m_rules.size(); ++row) {
        if (m_rules.at(row).id == id) {
            return row;
        }
    }
    return -1;
}

void RulesPage::showError(const QString &message)
{
    QMessageBox::critical(this, QStringLiteral("规则保存失败"), message);
}

void RulesPage::updateRuleStates(
    const QHash<int, monitor::RulePublicState> &states)
{
    m_states = states;
    for (int row = 0; row < m_rules.size(); ++row) {
        auto *item = m_table->item(row, 11);
        if (!item) {
            continue;
        }
        const monitor::Rule &rule = m_rules.at(row);
        const auto state = m_states.value(rule.id);
        item->setText(rule.enabled
            ? (state.label.isEmpty() ? QStringLiteral("等待") : state.label)
            : QStringLiteral("停用"));
    }
}

} // namespace ui

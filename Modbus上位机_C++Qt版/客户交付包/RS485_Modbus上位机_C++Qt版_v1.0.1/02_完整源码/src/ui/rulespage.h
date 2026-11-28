#pragma once

#include "core/ruleengine.h"
#include "core/settings.h"
#include "core/storage.h"

#include <QWidget>

class QCheckBox;
class QTableWidget;

namespace ui {

class RulesPage : public QWidget {
    Q_OBJECT

public:
    explicit RulesPage(monitor::Storage *storage,
                       const monitor::Settings &settings,
                       QWidget *parent = nullptr);

    QVector<monitor::Rule> rules() const { return m_rules; }
    void setSettings(const monitor::Settings &settings);
    void setAutoRulesEnabled(bool enabled);
    bool restoreRules(const QVector<monitor::Rule> &rules);
    void updateRuleStates(
        const QHash<int, monitor::RulePublicState> &states);

signals:
    void rulesChanged(const QVector<monitor::Rule> &rules);
    void autoEnabledChanged(bool enabled);

private:
    void refreshTable();
    void addRule();
    void editSelectedRule();
    void toggleSelectedRule();
    void deleteSelectedRule();
    void applyRuleDialog(monitor::Rule rule);
    void saveAndRefresh();
    int selectedRuleId() const;
    int rowForRule(int id) const;
    void showError(const QString &message);

    monitor::Storage *m_storage = nullptr;
    monitor::Settings m_settings;
    QVector<monitor::Rule> m_rules;
    QHash<int, monitor::RulePublicState> m_states;
    QCheckBox *m_autoEnabled = nullptr;
    QTableWidget *m_table = nullptr;
};

} // namespace ui

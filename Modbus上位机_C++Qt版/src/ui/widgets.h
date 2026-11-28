#pragma once

#include <QFrame>
#include <QLabel>

class QVBoxLayout;

namespace ui {

void repolish(QWidget *widget);

class StateBadge : public QLabel {
    Q_OBJECT

public:
    explicit StateBadge(const QString &text = QStringLiteral("OFF"),
                        QWidget *parent = nullptr);
    void setActive(bool active,
                   const QString &onText = QStringLiteral("ON"),
                   const QString &offText = QStringLiteral("OFF"));
};

class IoRow : public QFrame {
    Q_OBJECT

public:
    explicit IoRow(const QString &code,
                   const QString &name,
                   QWidget *parent = nullptr);
    void setState(bool active, const QString &changedAt = {});
    void setName(const QString &name);

private:
    QLabel *m_name = nullptr;
    StateBadge *m_badge = nullptr;
    QLabel *m_time = nullptr;
};

class GroupPanel : public QFrame {
    Q_OBJECT

public:
    explicit GroupPanel(const QString &title, QWidget *parent = nullptr);
    void setTitle(const QString &title);
    void addSectionLabel(const QString &text);
    void addWidget(QWidget *widget);

private:
    QVBoxLayout *m_layout = nullptr;
    QLabel *m_title = nullptr;
};

} // namespace ui

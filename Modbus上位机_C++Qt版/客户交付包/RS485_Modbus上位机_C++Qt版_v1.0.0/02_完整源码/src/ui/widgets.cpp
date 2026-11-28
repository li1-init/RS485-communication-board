#include "ui/widgets.h"

#include <QHBoxLayout>
#include <QSizePolicy>
#include <QStyle>
#include <QVBoxLayout>

namespace ui {

void repolish(QWidget *widget)
{
    if (!widget) {
        return;
    }
    widget->style()->unpolish(widget);
    widget->style()->polish(widget);
    widget->update();
}

StateBadge::StateBadge(const QString &text, QWidget *parent)
    : QLabel(text, parent)
{
    setObjectName(QStringLiteral("stateBadge"));
    setAlignment(Qt::AlignCenter);
    setProperty("active", QStringLiteral("false"));
    setMinimumWidth(48);
}

void StateBadge::setActive(bool active,
                           const QString &onText,
                           const QString &offText)
{
    setText(active ? onText : offText);
    setProperty("active", active ? QStringLiteral("true")
                                 : QStringLiteral("false"));
    repolish(this);
}

IoRow::IoRow(const QString &code, const QString &name, QWidget *parent)
    : QFrame(parent)
{
    setObjectName(QStringLiteral("ioRow"));
    auto *layout = new QHBoxLayout(this);
    layout->setContentsMargins(7, 4, 7, 4);
    layout->setSpacing(7);

    auto *codeLabel = new QLabel(code, this);
    codeLabel->setObjectName(QStringLiteral("channelCode"));
    codeLabel->setFixedWidth(39);
    m_name = new QLabel(name, this);
    m_name->setObjectName(QStringLiteral("channelName"));
    m_name->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    m_badge = new StateBadge(QStringLiteral("OFF"), this);
    m_time = new QLabel(QStringLiteral("--"), this);
    m_time->setObjectName(QStringLiteral("channelTime"));
    m_time->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    m_time->setMinimumWidth(76);

    layout->addWidget(codeLabel);
    layout->addWidget(m_name, 1);
    layout->addWidget(m_badge);
    layout->addWidget(m_time);
}

void IoRow::setState(bool active, const QString &changedAt)
{
    m_badge->setActive(active);
    if (!changedAt.isEmpty()) {
        m_time->setText(changedAt);
    }
}

void IoRow::setName(const QString &name)
{
    m_name->setText(name);
}

GroupPanel::GroupPanel(const QString &title, QWidget *parent)
    : QFrame(parent)
    , m_layout(new QVBoxLayout(this))
{
    setObjectName(QStringLiteral("groupPanel"));
    m_layout->setContentsMargins(11, 12, 11, 11);
    m_layout->setSpacing(7);
    m_title = new QLabel(title, this);
    m_title->setObjectName(QStringLiteral("groupTitle"));
    m_layout->addWidget(m_title);
}

void GroupPanel::setTitle(const QString &title)
{
    m_title->setText(title);
}

void GroupPanel::addSectionLabel(const QString &text)
{
    auto *label = new QLabel(text, this);
    label->setObjectName(QStringLiteral("sectionLabel"));
    m_layout->addWidget(label);
}

void GroupPanel::addWidget(QWidget *widget)
{
    m_layout->addWidget(widget);
}

} // namespace ui

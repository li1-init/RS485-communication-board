#include "ui/monitorpage.h"

#include "ui/widgets.h"

#include <QDateTime>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QScrollArea>
#include <QVBoxLayout>

namespace ui {

AdcCard::AdcCard(int index, QWidget *parent)
    : QFrame(parent)
{
    setObjectName(QStringLiteral("metricCard"));
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(13, 10, 13, 10);
    layout->setSpacing(4);
    auto *title = new QLabel(QStringLiteral("ADC %1").arg(index + 1), this);
    title->setObjectName(QStringLiteral("metricTitle"));
    m_raw = new QLabel(QStringLiteral("原始值：--"), this);
    m_raw->setObjectName(QStringLiteral("metricRaw"));
    m_raw->setWordWrap(true);
    m_average = new QLabel(QStringLiteral("--"), this);
    m_average->setObjectName(QStringLiteral("metricValue"));
    m_voltage = new QLabel(QStringLiteral("电压：--"), this);
    m_voltage->setObjectName(QStringLiteral("metricRaw"));
    m_valid = new QLabel(QStringLiteral("等待数据"), this);
    m_valid->setObjectName(QStringLiteral("metricValid"));
    m_valid->setProperty("valid", QStringLiteral("true"));
    layout->addWidget(title);
    layout->addWidget(m_raw);
    layout->addWidget(m_average);
    layout->addWidget(m_voltage);
    layout->addWidget(m_valid);
}

void AdcCard::updateValues(const QVector<quint16> &raw,
                           double average,
                           double voltage,
                           bool valid)
{
    QStringList rawValues;
    for (quint16 value : raw) {
        rawValues.append(QString::number(value));
    }
    m_raw->setText(QStringLiteral("原始值：%1").arg(
        rawValues.isEmpty() ? QStringLiteral("--")
                            : rawValues.join(QStringLiteral(" / "))));
    m_average->setText(QString::number(average, 'f', 2));
    m_voltage->setText(QStringLiteral("电压：%1 V")
                           .arg(QString::number(voltage, 'f', 3)));
    m_valid->setText(valid ? QStringLiteral("有效")
                           : QStringLiteral("超出有效范围"));
    m_valid->setProperty("valid", valid ? QStringLiteral("true")
                                        : QStringLiteral("false"));
    repolish(m_valid);
}

MonitorPage::MonitorPage(const monitor::Settings &settings, QWidget *parent)
    : QWidget(parent)
    , m_settings(settings)
{
    auto *pageLayout = new QVBoxLayout(this);
    pageLayout->setContentsMargins(12, 12, 12, 12);
    pageLayout->setSpacing(10);
    auto *scroll = new QScrollArea(this);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    auto *content = new QWidget(scroll);
    auto *contentLayout = new QVBoxLayout(content);
    contentLayout->setContentsMargins(0, 0, 0, 0);
    contentLayout->setSpacing(10);
    contentLayout->addWidget(buildAdcPanel());
    contentLayout->addWidget(buildIoPanels(), 1);
    contentLayout->addWidget(buildControlPanel());
    scroll->setWidget(content);
    pageLayout->addWidget(scroll);
    updateHeadings();
}

QFrame *MonitorPage::buildAdcPanel()
{
    auto *panel = new QFrame(this);
    panel->setObjectName(QStringLiteral("groupPanel"));
    auto *layout = new QVBoxLayout(panel);
    layout->setContentsMargins(11, 11, 11, 11);
    layout->setSpacing(8);
    auto *header = new QHBoxLayout();
    m_adcTitle = new QLabel(panel);
    m_adcTitle->setObjectName(QStringLiteral("groupTitle"));
    m_adcNote = new QLabel(panel);
    m_adcNote->setObjectName(QStringLiteral("appSubtitle"));
    header->addWidget(m_adcTitle);
    header->addStretch(1);
    header->addWidget(m_adcNote);
    layout->addLayout(header);

    auto *cards = new QHBoxLayout();
    cards->setSpacing(9);
    for (int index = 0; index < 4; ++index) {
        auto *card = new AdcCard(index, panel);
        cards->addWidget(card, 1);
        m_adcCards.append(card);
    }
    layout->addLayout(cards);
    m_adcStatus = new QLabel(QStringLiteral("设备状态字：--"), panel);
    m_adcStatus->setObjectName(QStringLiteral("appSubtitle"));
    layout->addWidget(m_adcStatus);
    return panel;
}

QWidget *MonitorPage::buildIoPanels()
{
    auto *container = new QWidget(this);
    auto *layout = new QHBoxLayout(container);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(10);

    m_inputPanel = new GroupPanel(QString(), container);
    const QVector<QPair<QString, QPair<int, int>>> inputGroups{
        {QStringLiteral("命令输入 IN1～IN5"), {0, 5}},
        {QStringLiteral("外部输入 IN6～IN10"), {5, 10}},
        {QStringLiteral("保留输入 IN11～IN12"), {10, 12}},
    };
    for (const auto &group : inputGroups) {
        m_inputPanel->addSectionLabel(group.first);
        for (int index = group.second.first; index < group.second.second; ++index) {
            auto *row = new IoRow(
                QStringLiteral("IN%1").arg(index + 1, 2, 10, QLatin1Char('0')),
                m_settings.inputNames.at(index), m_inputPanel);
            m_inputPanel->addWidget(row);
            m_inputRows.append(row);
        }
    }

    m_outputPanel = new GroupPanel(QString(), container);
    m_outputPanel->addSectionLabel(QStringLiteral("直接输出 OUT1～OUT6"));
    for (int index = 0; index < 6; ++index) {
        auto *row = new IoRow(
            QStringLiteral("OUT%1").arg(index + 1, 2, 10, QLatin1Char('0')),
            m_settings.outputNames.at(index), m_outputPanel);
        m_outputPanel->addWidget(row);
        m_outputRows.append(row);
    }
    m_outputPanel->addSectionLabel(QStringLiteral("内部逻辑 OUT7～OUT12（只读）"));
    for (int index = 6; index < 12; ++index) {
        auto *row = new IoRow(
            QStringLiteral("OUT%1").arg(index + 1, 2, 10, QLatin1Char('0')),
            m_settings.outputNames.at(index), m_outputPanel);
        m_outputPanel->addWidget(row);
        m_outputRows.append(row);
    }
    layout->addWidget(m_inputPanel, 1);
    layout->addWidget(m_outputPanel, 1);
    return container;
}

QFrame *MonitorPage::buildControlPanel()
{
    auto *panel = new QFrame(this);
    panel->setObjectName(QStringLiteral("groupPanel"));
    auto *layout = new QGridLayout(panel);
    layout->setContentsMargins(11, 11, 11, 11);
    layout->setHorizontalSpacing(7);
    layout->setVerticalSpacing(8);
    auto *title = new QLabel(QStringLiteral("控制命令"), panel);
    title->setObjectName(QStringLiteral("groupTitle"));
    auto *note = new QLabel(
        QStringLiteral("命令与直接输出均使用 FC05，并等待设备确认"), panel);
    note->setObjectName(QStringLiteral("appSubtitle"));
    layout->addWidget(title, 0, 0, 1, 2);
    layout->addWidget(note, 0, 2, 1, 7);

    auto *commandLabel = new QLabel(QStringLiteral("命令触发"), panel);
    commandLabel->setObjectName(QStringLiteral("sectionLabel"));
    layout->addWidget(commandLabel, 1, 0);
    for (int index = 0; index < 5; ++index) {
        auto *button = new QPushButton(
            QStringLiteral("命令%1  OFF").arg(index + 1), panel);
        connect(button, &QPushButton::clicked, this, [this, index] {
            emit commandToggled(index);
        });
        layout->addWidget(button, 1, index + 1);
        m_commandButtons.append(button);
    }

    auto *directLabel = new QLabel(QStringLiteral("直接输出"), panel);
    directLabel->setObjectName(QStringLiteral("sectionLabel"));
    layout->addWidget(directLabel, 2, 0);
    for (int index = 0; index < 6; ++index) {
        auto *button = new QPushButton(
            QStringLiteral("OUT%1  OFF").arg(index + 1), panel);
        connect(button, &QPushButton::clicked, this, [this, index] {
            emit directToggled(index);
        });
        layout->addWidget(button, 2, index + 1);
        m_directButtons.append(button);
    }
    m_allOff = new QPushButton(QStringLiteral("全部关闭"), panel);
    m_allOff->setProperty("role", QStringLiteral("danger"));
    connect(m_allOff, &QPushButton::clicked, this, &MonitorPage::allOffRequested);
    layout->addWidget(m_allOff, 1, 7, 2, 1);
    for (int column = 1; column < 7; ++column) {
        layout->setColumnStretch(column, 1);
    }
    setControlsEnabled(false);
    return panel;
}

void MonitorPage::setSettings(const monitor::Settings &settings)
{
    m_settings = settings;
    updateHeadings();
    rebuildNames();
    updateControlAvailability();
}

void MonitorPage::updateHeadings()
{
    if (m_adcTitle) {
        m_adcTitle->setText(
            QStringLiteral("%1 路模拟量").arg(m_settings.adcChannelCount));
    }
    if (m_adcNote) {
        m_adcNote->setText(
            QStringLiteral("每路 %1 次采样 · 显示平均值与换算电压 · 默认 FC%2")
                .arg(m_settings.adcSamplesPerChannel)
                .arg(m_settings.adcFunction, 2, 10, QLatin1Char('0')));
    }
    if (m_inputPanel) {
        m_inputPanel->setTitle(
            QStringLiteral("%1 路输入状态").arg(m_settings.inputCount));
    }
    if (m_outputPanel) {
        m_outputPanel->setTitle(
            QStringLiteral("%1 路输出状态").arg(m_settings.outputCount));
    }
}

void MonitorPage::rebuildNames()
{
    const auto updateRows = [](const QVector<IoRow *> &rows, const QStringList &names) {
        for (int index = 0; index < rows.size() && index < names.size(); ++index) {
            rows.at(index)->setName(names.at(index));
        }
    };
    updateRows(m_inputRows, m_settings.inputNames);
    updateRows(m_outputRows, m_settings.outputNames);
    for (int index = 0; index < m_commandButtons.size(); ++index) {
        m_commandButtons[index]->setToolTip(m_settings.commandNames.at(index));
    }
}

void MonitorPage::setControlsEnabled(bool enabled)
{
    m_controlsEnabled = enabled;
    updateControlAvailability();
}

void MonitorPage::updateControlAvailability()
{
    for (QPushButton *button : m_commandButtons) {
        const int index = m_commandButtons.indexOf(button);
        button->setVisible(index < m_settings.commandCount);
        button->setEnabled(m_controlsEnabled
                           && index < m_settings.commandCount);
    }
    for (QPushButton *button : m_directButtons) {
        const int index = m_directButtons.indexOf(button);
        button->setVisible(index < m_settings.directOutputCount);
        button->setEnabled(m_controlsEnabled
                           && index < m_settings.directOutputCount);
    }
    m_allOff->setEnabled(m_controlsEnabled);
    for (int index = 0; index < m_adcCards.size(); ++index) {
        m_adcCards[index]->setVisible(index < m_settings.adcChannelCount);
    }
    for (int index = 0; index < m_inputRows.size(); ++index) {
        m_inputRows[index]->setVisible(index < m_settings.inputCount);
    }
    for (int index = 0; index < m_outputRows.size(); ++index) {
        m_outputRows[index]->setVisible(index < m_settings.outputCount);
    }
}

void MonitorPage::updateSample(const monitor::Sample &sample)
{
    m_lastSampleTime = QDateTime::fromString(sample.timestamp, Qt::ISODateWithMs);
    if (!m_lastSampleTime.isValid()) {
        m_lastSampleTime = QDateTime::fromString(sample.timestamp, Qt::ISODate);
    }
    for (int index = 0; index < m_adcCards.size(); ++index) {
        const int start = index * sample.adcSamples;
        QVector<quint16> raw;
        for (int n = 0; n < sample.adcSamples; ++n) {
            const int position = start + n;
            if (position < sample.adcRaw.size()) {
                raw.append(sample.adcRaw.at(position));
            }
        }
        m_adcCards[index]->updateValues(
            raw,
            index < sample.adcAverages.size() ? sample.adcAverages.at(index) : 0,
            index < sample.adcVoltages.size() ? sample.adcVoltages.at(index) : 0,
            index < sample.adcValid.size() ? sample.adcValid.at(index) : false);
    }
    m_adcStatus->setText(sample.statusWord >= 0
        ? QStringLiteral("设备状态字：") + QStringLiteral("0x%1")
              .arg(sample.statusWord, 4, 16, QLatin1Char('0'))
        : QStringLiteral("设备状态字：未配置"));
    const QString stamp = m_lastSampleTime.toString(QStringLiteral("HH:mm:ss"));
    if (!m_ioInitialized) {
        m_inputTimes.fill(stamp);
        m_outputTimes.fill(stamp);
        m_ioInitialized = true;
    }
    for (int index = 0; index < qMin(12, sample.inputs.size()); ++index) {
        if (sample.inputs.at(index) != m_inputs.at(index)) {
            m_inputTimes[index] = stamp;
        }
        m_inputs[index] = sample.inputs.at(index);
        m_inputRows.at(index)->setState(m_inputs.at(index), m_inputTimes.at(index));
    }
    for (int index = 0; index < qMin(12, sample.outputs.size()); ++index) {
        if (sample.outputs.at(index) != m_outputs.at(index)) {
            m_outputTimes[index] = stamp;
        }
        m_outputs[index] = sample.outputs.at(index);
        m_outputRows.at(index)->setState(m_outputs.at(index),
                                         m_outputTimes.at(index));
    }
    for (int index = 0; index < qMin(5, sample.commandStates.size()); ++index) {
        m_commands[index] = sample.commandStates.at(index);
    }
    updateControlButtons();
    // 控制区可用性只由外部 setControlsEnabled(bool) 决定：MainWindow 会按连接状态
    // （connected/online 才启用）调用它。采样回调不得在此重新启用按钮，否则用户断开
    // 连接后，队列中残留的采样会把控制区重新点亮，造成“仍在线”的误导。
}

void MonitorPage::updateControlButtons()
{
    for (int index = 0; index < m_commandButtons.size(); ++index) {
        const bool active = m_commands.at(index);
        m_commandButtons[index]->setText(
            QStringLiteral("命令%1  %2")
                .arg(index + 1)
                .arg(active ? QStringLiteral("ON") : QStringLiteral("OFF")));
        m_commandButtons[index]->setProperty(
            "state", active ? QStringLiteral("on") : QStringLiteral("off"));
        repolish(m_commandButtons[index]);
    }
    for (int index = 0; index < m_directButtons.size(); ++index) {
        const bool active = m_outputs.at(index);
        m_directButtons[index]->setText(
            QStringLiteral("OUT%1  %2")
                .arg(index + 1)
                .arg(active ? QStringLiteral("ON") : QStringLiteral("OFF")));
        m_directButtons[index]->setProperty(
            "state", active ? QStringLiteral("on") : QStringLiteral("off"));
        repolish(m_directButtons[index]);
    }
}

} // namespace ui

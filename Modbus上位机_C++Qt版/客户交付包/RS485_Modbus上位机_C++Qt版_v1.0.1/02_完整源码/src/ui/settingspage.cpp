#include "ui/settingspage.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QScrollArea>
#include <QSpinBox>
#include <QVBoxLayout>

#include <algorithm>

namespace ui {

SettingsPage::SettingsPage(const monitor::Settings &settings, QWidget *parent)
    : QWidget(parent)
    , m_settings(settings)
{
    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(12, 12, 12, 12);
    auto *scroll = new QScrollArea(this);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    auto *content = new QWidget(scroll);
    auto *layout = new QVBoxLayout(content);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(10);
    auto *columns = new QHBoxLayout();
    columns->setSpacing(10);
    columns->addWidget(buildCommunicationGroup(), 1);
    columns->addWidget(buildRegisterGroup(), 1);
    layout->addLayout(columns);
    layout->addWidget(buildSafetyGroup());
    layout->addStretch(1);
    scroll->setWidget(content);
    outer->addWidget(scroll);
    setSettings(settings);
}

QWidget *SettingsPage::buildCommunicationGroup()
{
    auto *group = new QGroupBox(QStringLiteral("串口与通信时序"), this);
    auto *form = new QFormLayout(group);
    form->setContentsMargins(12, 18, 12, 12);
    form->setVerticalSpacing(8);
    m_bytesize = new QComboBox(group);
    for (int value = 5; value <= 8; ++value) {
        m_bytesize->addItem(QString::number(value), value);
    }
    form->addRow(QStringLiteral("数据位"), m_bytesize);
    m_parity = new QComboBox(group);
    m_parity->addItem(QStringLiteral("无校验 (N)"), QStringLiteral("N"));
    m_parity->addItem(QStringLiteral("偶校验 (E)"), QStringLiteral("E"));
    m_parity->addItem(QStringLiteral("奇校验 (O)"), QStringLiteral("O"));
    form->addRow(QStringLiteral("校验位"), m_parity);
    m_stopbits = new QComboBox(group);
    m_stopbits->addItem(QStringLiteral("1"), 1.0);
    m_stopbits->addItem(QStringLiteral("1.5"), 1.5);
    m_stopbits->addItem(QStringLiteral("2"), 2.0);
    form->addRow(QStringLiteral("停止位"), m_stopbits);
    m_poll = makeSpin(100, 86400000, QStringLiteral(" ms"));
    form->addRow(QStringLiteral("采集周期"), m_poll);
    m_timeout = makeSpin(50, 60000, QStringLiteral(" ms"));
    form->addRow(QStringLiteral("响应超时"), m_timeout);
    m_retry = makeSpin(0, 10, QStringLiteral(" 次"));
    form->addRow(QStringLiteral("读取失败重试"), m_retry);
    m_offline = makeSpin(1, 100, QStringLiteral(" 次"));
    form->addRow(QStringLiteral("连续失败离线"), m_offline);
    m_turnaround = makeSpin(0, 10000, QStringLiteral(" ms"));
    form->addRow(QStringLiteral("收发切换等待"), m_turnaround);
    m_reconnect = new QLineEdit(group);
    m_reconnect->setPlaceholderText(QStringLiteral("2000,5000,10000"));
    form->addRow(QStringLiteral("重连间隔"), m_reconnect);
    return group;
}

QWidget *SettingsPage::buildRegisterGroup()
{
    auto *group = new QGroupBox(QStringLiteral("AD 与寄存器映射"), this);
    auto *form = new QFormLayout(group);
    form->setContentsMargins(12, 18, 12, 12);
    form->setVerticalSpacing(8);
    m_adcFunction = new QComboBox(group);
    m_adcFunction->addItem(QStringLiteral("04 - 输入寄存器"), 4);
    m_adcFunction->addItem(QStringLiteral("03 - 保持寄存器"), 3);
    form->addRow(QStringLiteral("AD 功能码"), m_adcFunction);
    m_adcAddress = makeSpin(0, 65535);
    form->addRow(QStringLiteral("AD 起始寄存器"), m_adcAddress);
    m_adcChannels = makeSpin(1, 4);
    form->addRow(QStringLiteral("AD 通道数"), m_adcChannels);
    m_adcSamples = makeSpin(1, 32);
    form->addRow(QStringLiteral("每路采样次数"), m_adcSamples);
    m_adcStatus = new QCheckBox(QStringLiteral("读取附加状态字"), group);
    form->addRow(QStringLiteral("设备状态字"), m_adcStatus);
    m_adcScale = new QDoubleSpinBox(group);
    m_adcScale->setRange(0.000000001, 1000000);
    m_adcScale->setDecimals(10);
    m_adcScale->setSingleStep(0.0001);
    form->addRow(QStringLiteral("原始码转电压系数"), m_adcScale);
    m_adcMin = makeSpin(-1000000, 1000000);
    form->addRow(QStringLiteral("AD 有效下限"), m_adcMin);
    m_adcMax = makeSpin(-1000000, 1000000);
    form->addRow(QStringLiteral("AD 有效上限"), m_adcMax);
    m_inputAddress = makeSpin(0, 65535);
    form->addRow(QStringLiteral("离散输入起始地址"), m_inputAddress);
    m_inputCount = makeSpin(1, 12);
    form->addRow(QStringLiteral("离散输入数量"), m_inputCount);
    m_outputAddress = makeSpin(0, 65535);
    form->addRow(QStringLiteral("输出状态起始地址"), m_outputAddress);
    m_outputCount = makeSpin(1, 12);
    form->addRow(QStringLiteral("输出状态数量"), m_outputCount);
    m_commandAddress = makeSpin(0, 65535);
    form->addRow(QStringLiteral("命令线圈起始地址"), m_commandAddress);
    m_commandCount = makeSpin(1, 5);
    form->addRow(QStringLiteral("命令线圈数量"), m_commandCount);
    m_directAddress = makeSpin(0, 65535);
    form->addRow(QStringLiteral("直接输出起始地址"), m_directAddress);
    m_directCount = makeSpin(1, 6);
    form->addRow(QStringLiteral("直接输出数量"), m_directCount);
    connect(m_adcChannels, &QSpinBox::valueChanged,
            this, [this] { updateAdcSampleLimit(); });
    connect(m_adcStatus, &QCheckBox::toggled,
            this, [this] { updateAdcSampleLimit(); });
    return group;
}

QWidget *SettingsPage::buildSafetyGroup()
{
    auto *group = new QGroupBox(QStringLiteral("安全与诊断"), this);
    auto *layout = new QHBoxLayout(group);
    layout->setContentsMargins(12, 18, 12, 12);
    m_safeStart = new QCheckBox(
        QStringLiteral("连接后进行安全初始化（全部关闭）"), group);
    m_diagnostic = new QCheckBox(
        QStringLiteral("记录 TX/RX 十六进制报文（维护诊断）"), group);
    layout->addWidget(m_safeStart);
    layout->addWidget(m_diagnostic);
    layout->addStretch(1);
    auto *note = new QLabel(
        QStringLiteral("寄存器默认值仅对内置模拟器预置；实机联调前必须按固件协议表核对。"),
        group);
    note->setObjectName(QStringLiteral("appSubtitle"));
    layout->addWidget(note);
    auto *saveButton = new QPushButton(QStringLiteral("保存设置"), group);
    saveButton->setProperty("role", QStringLiteral("primary"));
    connect(saveButton, &QPushButton::clicked, this, &SettingsPage::save);
    layout->addWidget(saveButton);
    return group;
}

QSpinBox *SettingsPage::makeSpin(int minimum,
                                 int maximum,
                                 const QString &suffix)
{
    auto *widget = new QSpinBox();
    widget->setRange(minimum, maximum);
    if (!suffix.isEmpty()) {
        widget->setSuffix(suffix);
    }
    return widget;
}

void SettingsPage::setSettings(const monitor::Settings &settings)
{
    m_settings = settings;
    updateAdcSampleLimit();
    m_bytesize->setCurrentIndex(qMax(0, m_bytesize->findData(settings.bytesize)));
    m_parity->setCurrentIndex(qMax(0, m_parity->findData(settings.parity)));
    m_stopbits->setCurrentIndex(qMax(0, m_stopbits->findData(settings.stopbits)));
    m_poll->setValue(settings.pollMs);
    m_timeout->setValue(settings.timeoutMs);
    m_retry->setValue(settings.retryCount);
    m_offline->setValue(settings.offlineAfter);
    m_turnaround->setValue(settings.turnaroundMs);
    QStringList delays;
    for (int delay : settings.reconnectDelaysMs) {
        delays.append(QString::number(delay));
    }
    m_reconnect->setText(delays.join(QLatin1Char(',')));
    m_adcFunction->setCurrentIndex(
        qMax(0, m_adcFunction->findData(settings.adcFunction)));
    m_adcAddress->setValue(settings.adcAddress);
    m_adcChannels->setValue(settings.adcChannelCount);
    m_adcSamples->setValue(settings.adcSamplesPerChannel);
    m_adcStatus->setChecked(settings.adcStatusRegister);
    m_adcScale->setValue(settings.adcScale);
    m_adcMin->setValue(settings.adcMin);
    m_adcMax->setValue(settings.adcMax);
    m_inputAddress->setValue(settings.inputAddress);
    m_inputCount->setValue(settings.inputCount);
    m_outputAddress->setValue(settings.outputAddress);
    m_outputCount->setValue(settings.outputCount);
    m_commandAddress->setValue(settings.commandAddress);
    m_commandCount->setValue(settings.commandCount);
    m_directAddress->setValue(settings.directOutputAddress);
    m_directCount->setValue(settings.directOutputCount);
    m_safeStart->setChecked(settings.safeOutputsOnConnect);
    m_diagnostic->setChecked(settings.diagnosticFrames);
}

monitor::Settings SettingsPage::settings() const
{
    monitor::Settings result;
    if (values(result)) {
        return result;
    }
    return m_settings;
}

bool SettingsPage::values(monitor::Settings &result, QString *error) const
{
    monitor::Settings values = m_settings;
    values.bytesize = m_bytesize->currentData().toInt();
    values.parity = m_parity->currentData().toString();
    values.stopbits = m_stopbits->currentData().toDouble();
    values.pollMs = m_poll->value();
    values.timeoutMs = m_timeout->value();
    values.retryCount = m_retry->value();
    values.offlineAfter = m_offline->value();
    values.turnaroundMs = m_turnaround->value();
    QVector<int> delays;
    const QStringList parts = m_reconnect->text().split(QLatin1Char(','));
    for (const QString &part : parts) {
        bool ok = false;
        const int delay = part.trimmed().toInt(&ok);
        if (!ok || delay < 100 || delay > 3600000) {
            if (error) {
                *error = QStringLiteral(
                    "重连间隔必须是 100～3600000 ms 之间的逗号分隔整数。");
            }
            return false;
        }
        delays.append(delay);
    }
    if (delays.isEmpty()) {
        if (error) {
            *error = QStringLiteral("重连间隔不能为空。");
        }
        return false;
    }
    values.reconnectDelaysMs = delays;
    values.adcFunction = m_adcFunction->currentData().toInt();
    values.adcAddress = m_adcAddress->value();
    values.adcChannelCount = m_adcChannels->value();
    values.adcSamplesPerChannel = m_adcSamples->value();
    values.adcStatusRegister = m_adcStatus->isChecked();
    values.adcScale = m_adcScale->value();
    values.adcMin = m_adcMin->value();
    values.adcMax = m_adcMax->value();
    values.inputAddress = m_inputAddress->value();
    values.inputCount = m_inputCount->value();
    values.outputAddress = m_outputAddress->value();
    values.outputCount = m_outputCount->value();
    values.commandAddress = m_commandAddress->value();
    values.commandCount = m_commandCount->value();
    values.directOutputAddress = m_directAddress->value();
    values.directOutputCount = m_directCount->value();
    values.safeOutputsOnConnect = m_safeStart->isChecked();
    values.diagnosticFrames = m_diagnostic->isChecked();
    if (values.adcChannelCount * values.adcSamplesPerChannel
            + (values.adcStatusRegister ? 1 : 0) > 125) {
        if (error) {
            *error = QStringLiteral(
                "AD 单次读取不能超过 125 个寄存器；请减少通道数、"
                "每路采样次数，或关闭附加状态字。");
        }
        return false;
    }
    const auto validateRange = [error](const QString &name,
                                       int address,
                                       int count) {
        if (address + count > 0x10000) {
            if (error) {
                *error = QStringLiteral("%1的起始地址加数量超出 65535。")
                             .arg(name);
            }
            return false;
        }
        return true;
    };
    if (!validateRange(QStringLiteral("AD 寄存器"),
                       values.adcAddress,
                       values.adcChannelCount * values.adcSamplesPerChannel
                           + (values.adcStatusRegister ? 1 : 0))
        || !validateRange(QStringLiteral("离散输入"),
                          values.inputAddress, values.inputCount)
        || !validateRange(QStringLiteral("输出状态"),
                          values.outputAddress, values.outputCount)
        || !validateRange(QStringLiteral("命令线圈"),
                          values.commandAddress, values.commandCount)
        || !validateRange(QStringLiteral("直接输出"),
                          values.directOutputAddress,
                          values.directOutputCount)) {
        return false;
    }
    if (values.adcMin > values.adcMax) {
        if (error) {
            *error = QStringLiteral("AD 有效下限不能大于上限。");
        }
        return false;
    }
    result = values;
    return true;
}

void SettingsPage::updateAdcSampleLimit()
{
    const int channels = std::max(1, m_adcChannels->value());
    const int statusRegisters = m_adcStatus->isChecked() ? 1 : 0;
    m_adcSamples->setMaximum(std::max(1, (125 - statusRegisters) / channels));
}

void SettingsPage::save()
{
    monitor::Settings values;
    QString error;
    if (!this->values(values, &error)) {
        QMessageBox::warning(this, QStringLiteral("设置无效"), error);
        return;
    }
    m_settings = values;
    emit settingsSaved(values);
}

} // namespace ui

#pragma once

#include "core/settings.h"

#include <QWidget>

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLineEdit;
class QSpinBox;

namespace ui {

class SettingsPage : public QWidget {
    Q_OBJECT

public:
    explicit SettingsPage(const monitor::Settings &settings,
                          QWidget *parent = nullptr);

    void setSettings(const monitor::Settings &settings);
    monitor::Settings settings() const;
    bool values(monitor::Settings &result, QString *error = nullptr) const;

signals:
    void settingsSaved(const monitor::Settings &settings);

private:
    QWidget *buildCommunicationGroup();
    QWidget *buildRegisterGroup();
    QWidget *buildSafetyGroup();
    void save();
    void updateAdcSampleLimit();
    static QSpinBox *makeSpin(int minimum,
                              int maximum,
                              const QString &suffix = {});

    monitor::Settings m_settings;
    QComboBox *m_bytesize = nullptr;
    QComboBox *m_parity = nullptr;
    QComboBox *m_stopbits = nullptr;
    QSpinBox *m_poll = nullptr;
    QSpinBox *m_timeout = nullptr;
    QSpinBox *m_retry = nullptr;
    QSpinBox *m_offline = nullptr;
    QSpinBox *m_turnaround = nullptr;
    QLineEdit *m_reconnect = nullptr;
    QComboBox *m_adcFunction = nullptr;
    QSpinBox *m_adcAddress = nullptr;
    QSpinBox *m_adcChannels = nullptr;
    QSpinBox *m_adcSamples = nullptr;
    QCheckBox *m_adcStatus = nullptr;
    QDoubleSpinBox *m_adcScale = nullptr;
    QSpinBox *m_adcMin = nullptr;
    QSpinBox *m_adcMax = nullptr;
    QSpinBox *m_inputAddress = nullptr;
    QSpinBox *m_inputCount = nullptr;
    QSpinBox *m_outputAddress = nullptr;
    QSpinBox *m_outputCount = nullptr;
    QSpinBox *m_commandAddress = nullptr;
    QSpinBox *m_commandCount = nullptr;
    QSpinBox *m_directAddress = nullptr;
    QSpinBox *m_directCount = nullptr;
    QCheckBox *m_safeStart = nullptr;
    QCheckBox *m_diagnostic = nullptr;
};

} // namespace ui

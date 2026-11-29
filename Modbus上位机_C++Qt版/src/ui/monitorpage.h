#pragma once

#include "core/settings.h"
#include "core/storage.h"

#include <QWidget>
#include <QFrame>

class QLabel;
class QPushButton;

namespace ui {

class IoRow;
class GroupPanel;

class AdcCard : public QFrame {
    Q_OBJECT

public:
    explicit AdcCard(int index, QWidget *parent = nullptr);
    void updateValues(const QVector<quint16> &raw,
                      double average,
                      double voltage,
                      bool valid);

private:
    QLabel *m_raw = nullptr;
    QLabel *m_average = nullptr;
    QLabel *m_voltage = nullptr;
    QLabel *m_valid = nullptr;
};

class MonitorPage : public QWidget {
    Q_OBJECT

public:
    explicit MonitorPage(const monitor::Settings &settings,
                         QWidget *parent = nullptr);

    void setSettings(const monitor::Settings &settings);
    void updateSample(const monitor::Sample &sample);
    void setControlsEnabled(bool enabled);
    void completeDirectCommand(int index, bool success, bool state);
    QDateTime lastSampleTime() const { return m_lastSampleTime; }
    QVector<bool> currentCommandStates() const { return m_commands; }
    QVector<bool> currentOutputs() const { return m_outputs; }

signals:
    void commandToggled(int index);
    void directToggled(int index, bool state);
    void allOffRequested();

private:
    QFrame *buildAdcPanel();
    QWidget *buildIoPanels();
    QFrame *buildControlPanel();
    void updateControlButtons();
    void rebuildNames();
    void updateHeadings();
    void updateControlAvailability();

    monitor::Settings m_settings;
    QVector<AdcCard *> m_adcCards;
    QLabel *m_adcTitle = nullptr;
    QLabel *m_adcNote = nullptr;
    QLabel *m_adcStatus = nullptr;
    GroupPanel *m_inputPanel = nullptr;
    GroupPanel *m_outputPanel = nullptr;
    QVector<IoRow *> m_inputRows;
    QVector<IoRow *> m_outputRows;
    QVector<QPushButton *> m_commandButtons;
    QVector<QPushButton *> m_directButtons;
    QVector<bool> m_pendingDirect = QVector<bool>(4, false);
    QPushButton *m_allOff = nullptr;
    QVector<bool> m_inputs = QVector<bool>(12, false);
    QVector<bool> m_outputs = QVector<bool>(12, false);
    QVector<bool> m_commands = QVector<bool>(5, false);
    QStringList m_inputTimes = QStringList(12, QStringLiteral("--"));
    QStringList m_outputTimes = QStringList(12, QStringLiteral("--"));
    QDateTime m_lastSampleTime;
    bool m_ioInitialized = false;
    bool m_controlsEnabled = false;
};

} // namespace ui

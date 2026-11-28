#pragma once

#include <QDateTime>
#include <QJsonObject>
#include <QSqlDatabase>
#include <QString>
#include <QStringList>
#include <QVector>

namespace monitor {

struct Sample {
    QString timestamp;
    QString deviceId;
    QVector<quint16> adcRaw;
    int adcSamples = 0;
    QVector<double> adcAverages;
    QVector<double> adcVoltages;
    QVector<bool> adcValid;
    QVector<bool> inputs;
    QVector<bool> outputs;
    QVector<bool> commandStates;
    int statusWord = -1;
    bool valid = true;
};

struct Rule {
    int id = 0;
    QString name;
    bool enabled = true;
    int channel = 1;
    QString direction = QStringLiteral("above");
    double threshold = 0.0;
    double hysteresis = 0.0;
    int durationMs = 0;
    QString targetType = QStringLiteral("command");
    int targetIndex = 0;
    bool triggerState = true;
    bool autoRelease = true;
    QString createdAt;
};

struct Event {
    QString deviceId;
    QString timestamp;
    QString category;
    QString level;
    QString message;
};

struct DataRow {
    QString timestamp;
    QString deviceId;
    QVector<double> adcAverages;
    QVector<double> adcVoltages;
    QVector<bool> inputs;
    QVector<bool> outputs;
    QVector<bool> commandStates;
    int statusWord = -1;
    bool valid = true;
};

struct EventRow {
    QString timestamp;
    QString deviceId;
    QString category;
    QString level;
    QString message;
};

class Storage {
public:
    explicit Storage(QString baseDir);
    ~Storage();

    bool isOpen() const;
    QString errorString() const;
    QString baseDir() const { return m_baseDir; }

    bool addSample(const Sample &sample, QString *error = nullptr);
    bool addEvent(const Event &event, QString *error = nullptr);
    // 批量写入：在同一个事务内提交，供单一存储线程合并落库使用。
    bool addSamples(const QVector<Sample> &samples, QString *error = nullptr);
    bool addEvents(const QVector<Event> &events, QString *error = nullptr);

    // 删除早于 days 天的历史采样/事件（含过期 CSV），返回删除的记录数。
    // error 仅在硬失败（数据库不可用/删除失败）时写入；warning 用于
    // “记录已删除但过期 CSV 或 WAL 检查点未完成”这类软失败，不影响返回值。
    // 这里不做 VACUUM（需要独占锁、可能阻塞采样写入），详见实现处说明。
    int purgeOlderThan(int days,
                       QString *error = nullptr,
                       QString *warning = nullptr);

    QVector<Rule> listRules() const;
    int saveRule(Rule rule, QString *error = nullptr);
    bool deleteRule(int id, QString *error = nullptr);
    bool replaceRules(const QVector<Rule> &rules, QString *error = nullptr);

    QVector<DataRow> queryData(const QString &day = {},
                               const QString &deviceId = {},
                               int limit = 2000,
                               QString *error = nullptr) const;
    QVector<EventRow> queryEvents(const QString &day = {},
                                  const QString &deviceId = {},
                                  int limit = 2000,
                                  QString *error = nullptr) const;
    QStringList listDevices(QString *error = nullptr) const;

    int exportData(const QString &path,
                   const QString &day = {},
                   const QString &deviceId = {},
                   QString *error = nullptr) const;
    int exportEvents(const QString &path,
                     const QString &day = {},
                     const QString &deviceId = {},
                     QString *error = nullptr) const;

private:
    bool createSchema(QString *error);
    bool insertSample(const Sample &sample, QString *error);
    bool insertEvent(const Event &event, QString *error);
    bool appendDataCsv(const Sample &sample, QString *error);
    bool appendEventCsv(const Event &event, QString *error);
    static bool appendRow(const QString &path,
                          const QStringList &header,
                          const QStringList &values,
                          QString *error);
    QSqlDatabase m_database;
    QString m_baseDir;
    QString m_connectionName;
    QString m_error;
};

QString timestampNow();
QString compactArray(const QVector<bool> &values);
QString compactArray(const QVector<double> &values);
QString compactArray(const QVector<quint16> &values);

} // namespace monitor

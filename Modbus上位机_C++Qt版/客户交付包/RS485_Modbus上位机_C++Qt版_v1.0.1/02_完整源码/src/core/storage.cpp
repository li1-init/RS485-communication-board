#include "core/storage.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>
#include <QSqlError>
#include <QSqlQuery>
#include <QTextStream>
#include <QUuid>
#include <QVariant>

namespace monitor {

namespace {

QString jsonBoolArray(const QVector<bool> &values)
{
    QJsonArray array;
    for (bool value : values) {
        array.append(value);
    }
    return QString::fromUtf8(QJsonDocument(array).toJson(QJsonDocument::Compact));
}

QString jsonNumberArray(const QVector<double> &values)
{
    QJsonArray array;
    for (double value : values) {
        array.append(value);
    }
    return QString::fromUtf8(QJsonDocument(array).toJson(QJsonDocument::Compact));
}

QString jsonIntArray(const QVector<quint16> &values)
{
    QJsonArray array;
    for (quint16 value : values) {
        array.append(static_cast<int>(value));
    }
    return QString::fromUtf8(QJsonDocument(array).toJson(QJsonDocument::Compact));
}

QVector<bool> parseBoolArray(const QVariant &value)
{
    QVector<bool> result;
    const QJsonDocument doc = QJsonDocument::fromJson(value.toString().toUtf8());
    if (!doc.isArray()) {
        return result;
    }
    for (const QJsonValue &entry : doc.array()) {
        result.append(entry.toBool());
    }
    return result;
}

QVector<double> parseNumberArray(const QVariant &value)
{
    QVector<double> result;
    const QJsonDocument doc = QJsonDocument::fromJson(value.toString().toUtf8());
    if (!doc.isArray()) {
        return result;
    }
    for (const QJsonValue &entry : doc.array()) {
        result.append(entry.toDouble());
    }
    return result;
}

QString csvEscape(QString text)
{
    text.replace(QLatin1Char('"'), QStringLiteral("\"\""));
    if (text.contains(QLatin1Char(',')) || text.contains(QLatin1Char('"'))
        || text.contains(QLatin1Char('\n')) || text.contains(QLatin1Char('\r'))) {
        return QStringLiteral("\"%1\"").arg(text);
    }
    return text;
}

QString csvLine(const QStringList &values)
{
    QStringList escaped;
    escaped.reserve(values.size());
    for (const QString &value : values) {
        escaped.append(csvEscape(value));
    }
    return escaped.join(QLatin1Char(',')) + QStringLiteral("\r\n");
}

QString dayOf(const QString &timestamp)
{
    return timestamp.size() >= 10 ? timestamp.left(10)
                                 : QDate::currentDate().toString(Qt::ISODate);
}

void setError(QString *error, const QString &message)
{
    if (error) {
        *error = message;
    }
}

QString queryError(const QSqlQuery &query)
{
    return query.lastError().text();
}

bool removeExpiredCsv(const QString &directory,
                      const QString &prefix,
                      const QDate &cutoffDate,
                      QString *error)
{
    const QDir dir(directory);
    const QFileInfoList files = dir.entryInfoList(
        {prefix + QStringLiteral("*.csv")}, QDir::Files);
    bool success = true;
    for (const QFileInfo &fi : files) {
        const QString dateText = fi.completeBaseName().mid(prefix.size());
        const QDate fileDate = QDate::fromString(dateText, Qt::ISODate);
        if (fileDate.isValid() && fileDate < cutoffDate
            && !QFile::remove(fi.absoluteFilePath())) {
            setError(error,
                     QStringLiteral("无法删除过期文件：%1")
                         .arg(fi.absoluteFilePath()));
            success = false;
        }
    }
    return success;
}

void appendWarning(QString *warning, const QString &message)
{
    if (!warning) {
        return;
    }
    if (!warning->isEmpty()) {
        *warning += QStringLiteral("；");
    }
    *warning += message;
}

// 时间戳以 ISO 字符串存储（yyyy-MM-ddTHH:mm:ss.zzz），因此可用半开区间
// [day, day+1) 命中 timestamp 索引；LIKE 'day%' 在默认排序规则下用不到索引，
// 90 天数据量会让历史查询和每日清理退化为全表扫描。
bool dayRange(const QString &day, QString *from, QString *to)
{
    if (from) {
        from->clear();
    }
    if (to) {
        to->clear();
    }
    if (day.isEmpty()) {
        return false;
    }
    const QDate date = QDate::fromString(day, Qt::ISODate);
    if (!date.isValid()) {
        return false;
    }
    if (from) {
        *from = date.toString(Qt::ISODate);
    }
    if (to) {
        *to = date.addDays(1).toString(Qt::ISODate);
    }
    return true;
}

void appendDayClause(const QString &day, QStringList *clauses, QVariantList *binds)
{
    QString from;
    QString to;
    if (dayRange(day, &from, &to)) {
        clauses->append(QStringLiteral("timestamp >= ? AND timestamp < ?"));
        binds->append(from);
        binds->append(to);
    } else if (!day.isEmpty()) {
        // 非法的日期文本：退回前缀匹配，至少不会误返回其它日期的数据。
        clauses->append(QStringLiteral("timestamp LIKE ?"));
        binds->append(day + QLatin1Char('%'));
    }
}

} // namespace

QString timestampNow()
{
    return QDateTime::currentDateTime().toString(Qt::ISODateWithMs);
}

QString compactArray(const QVector<bool> &values)
{
    QString result;
    for (bool value : values) {
        result.append(value ? QLatin1Char('1') : QLatin1Char('0'));
    }
    return result.isEmpty() ? QStringLiteral("[]") : result;
}

QString compactArray(const QVector<double> &values)
{
    QStringList result;
    for (double value : values) {
        result.append(QString::number(value, 'f', 2));
    }
    return result.join(QStringLiteral(" / "));
}

QString compactArray(const QVector<quint16> &values)
{
    QStringList result;
    for (quint16 value : values) {
        result.append(QString::number(value));
    }
    return result.join(QStringLiteral(" / "));
}

Storage::Storage(QString baseDir)
    : m_baseDir(QDir::cleanPath(baseDir))
    , m_connectionName(QStringLiteral("modbus_monitor_%1")
                           .arg(QUuid::createUuid().toString(QUuid::WithoutBraces)))
{
    QDir().mkpath(m_baseDir);
    QDir().mkpath(QDir(m_baseDir).filePath(QStringLiteral("data")));
    QDir().mkpath(QDir(m_baseDir).filePath(QStringLiteral("logs")));

    m_database = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"),
                                            m_connectionName);
    m_database.setDatabaseName(
        QDir(m_baseDir).filePath(QStringLiteral("modbus_monitor.db")));
    if (!m_database.open()) {
        m_error = m_database.lastError().text();
        return;
    }

    QSqlQuery pragma(m_database);
    pragma.exec(QStringLiteral("PRAGMA journal_mode=WAL"));
    pragma.exec(QStringLiteral("PRAGMA synchronous=NORMAL"));
    pragma.exec(QStringLiteral("PRAGMA busy_timeout=5000"));
    QString schemaError;
    if (!createSchema(&schemaError)) {
        m_error = schemaError;
    }
}

Storage::~Storage()
{
    if (m_database.isOpen()) {
        m_database.close();
    }
    m_database = QSqlDatabase();
    QSqlDatabase::removeDatabase(m_connectionName);
}

bool Storage::isOpen() const
{
    return m_database.isOpen() && m_error.isEmpty();
}

QString Storage::errorString() const
{
    return m_error;
}

bool Storage::createSchema(QString *error)
{
    const QStringList statements{
        QStringLiteral(
            "CREATE TABLE IF NOT EXISTS settings ("
            " key TEXT PRIMARY KEY, value TEXT NOT NULL)"),
        QStringLiteral(
            "CREATE TABLE IF NOT EXISTS rules ("
            " id INTEGER PRIMARY KEY AUTOINCREMENT,"
            " name TEXT NOT NULL, enabled INTEGER NOT NULL DEFAULT 1,"
            " channel INTEGER NOT NULL, direction TEXT NOT NULL,"
            " threshold REAL NOT NULL, hysteresis REAL NOT NULL DEFAULT 0,"
            " duration_ms INTEGER NOT NULL DEFAULT 0,"
            " target_type TEXT NOT NULL, target_index INTEGER NOT NULL,"
            " trigger_state INTEGER NOT NULL DEFAULT 1,"
            " auto_release INTEGER NOT NULL DEFAULT 1,"
            " created_at TEXT NOT NULL)"),
        QStringLiteral(
            "CREATE TABLE IF NOT EXISTS data_samples ("
            " id INTEGER PRIMARY KEY AUTOINCREMENT,"
            " device_id TEXT NOT NULL, timestamp TEXT NOT NULL,"
            " adc_raw TEXT NOT NULL, adc_averages TEXT NOT NULL,"
            " adc_voltages TEXT NOT NULL, input_states TEXT NOT NULL,"
            " output_states TEXT NOT NULL,"
            " command_states TEXT NOT NULL DEFAULT '[]',"
            " status_word INTEGER, valid INTEGER NOT NULL DEFAULT 1)"),
        QStringLiteral(
            "CREATE INDEX IF NOT EXISTS idx_data_time ON data_samples(timestamp)"),
        QStringLiteral(
            "CREATE TABLE IF NOT EXISTS events ("
            " id INTEGER PRIMARY KEY AUTOINCREMENT,"
            " device_id TEXT NOT NULL, timestamp TEXT NOT NULL,"
            " category TEXT NOT NULL, level TEXT NOT NULL,"
            " message TEXT NOT NULL)"),
        QStringLiteral(
            "CREATE INDEX IF NOT EXISTS idx_events_time ON events(timestamp)"),
    };
    for (const QString &statement : statements) {
        QSqlQuery query(m_database);
        if (!query.exec(statement)) {
            setError(error, queryError(query));
            return false;
        }
    }

    const auto ensureColumn = [this, error](
                                  const QString &table,
                                  const QString &column,
                                  const QString &definition) {
        QSqlQuery info(m_database);
        if (!info.exec(QStringLiteral("PRAGMA table_info(%1)").arg(table))) {
            setError(error, queryError(info));
            return false;
        }
        bool present = false;
        while (info.next()) {
            if (info.value(1).toString() == column) {
                present = true;
                break;
            }
        }
        if (present) {
            return true;
        }
        QSqlQuery alter(m_database);
        if (!alter.exec(QStringLiteral("ALTER TABLE %1 ADD COLUMN %2 %3")
                            .arg(table, column, definition))) {
            setError(error, queryError(alter));
            return false;
        }
        return true;
    };

    if (!ensureColumn(QStringLiteral("rules"), QStringLiteral("trigger_state"),
                      QStringLiteral("INTEGER NOT NULL DEFAULT 1"))
        || !ensureColumn(QStringLiteral("rules"), QStringLiteral("auto_release"),
                         QStringLiteral("INTEGER NOT NULL DEFAULT 1"))
        || !ensureColumn(QStringLiteral("rules"), QStringLiteral("created_at"),
                         QStringLiteral("TEXT NOT NULL DEFAULT ''"))
        || !ensureColumn(QStringLiteral("data_samples"),
                         QStringLiteral("command_states"),
                         QStringLiteral("TEXT NOT NULL DEFAULT '[]'"))
        || !ensureColumn(QStringLiteral("data_samples"),
                         QStringLiteral("status_word"),
                         QStringLiteral("INTEGER"))
        || !ensureColumn(QStringLiteral("data_samples"),
                         QStringLiteral("valid"),
                         QStringLiteral("INTEGER NOT NULL DEFAULT 1"))) {
        return false;
    }

    QSqlQuery current(m_database);
    int userVersion = 0;
    if (current.exec(QStringLiteral("PRAGMA user_version")) && current.next()) {
        userVersion = current.value(0).toInt();
    }
    // 只在版本偏低时提升，避免把更高版本的数据库降级标记。
    if (userVersion < 2) {
        QSqlQuery version(m_database);
        if (!version.exec(QStringLiteral("PRAGMA user_version=2"))) {
            setError(error, queryError(version));
            return false;
        }
    }
    return true;
}

bool Storage::insertSample(const Sample &sample, QString *error)
{
    QSqlQuery query(m_database);
    if (!query.prepare(QStringLiteral(
            "INSERT INTO data_samples(device_id, timestamp, adc_raw,"
            " adc_averages, adc_voltages, input_states, output_states,"
            " command_states, status_word, valid)"
            " VALUES(?, ?, ?, ?, ?, ?, ?, ?, ?, ?)"))) {
        setError(error, queryError(query));
        return false;
    }
    query.addBindValue(sample.deviceId);
    query.addBindValue(sample.timestamp);
    query.addBindValue(jsonIntArray(sample.adcRaw));
    query.addBindValue(jsonNumberArray(sample.adcAverages));
    query.addBindValue(jsonNumberArray(sample.adcVoltages));
    query.addBindValue(jsonBoolArray(sample.inputs));
    query.addBindValue(jsonBoolArray(sample.outputs));
    query.addBindValue(jsonBoolArray(sample.commandStates));
    if (sample.statusWord >= 0) {
        query.addBindValue(sample.statusWord);
    } else {
        query.addBindValue(QVariant(QMetaType(QMetaType::Int)));
    }
    query.addBindValue(sample.valid ? 1 : 0);
    if (!query.exec()) {
        setError(error, queryError(query));
        return false;
    }
    return true;
}

bool Storage::insertEvent(const Event &event, QString *error)
{
    QSqlQuery query(m_database);
    if (!query.prepare(QStringLiteral(
            "INSERT INTO events(device_id, timestamp, category, level, message)"
            " VALUES(?, ?, ?, ?, ?)"))) {
        setError(error, queryError(query));
        return false;
    }
    query.addBindValue(event.deviceId);
    query.addBindValue(event.timestamp);
    query.addBindValue(event.category);
    query.addBindValue(event.level);
    query.addBindValue(event.message);
    if (!query.exec()) {
        setError(error, queryError(query));
        return false;
    }
    return true;
}

bool Storage::addSample(const Sample &sample, QString *error)
{
    return addSamples(QVector<Sample>{sample}, error);
}

bool Storage::addEvent(const Event &event, QString *error)
{
    return addEvents(QVector<Event>{event}, error);
}

bool Storage::addSamples(const QVector<Sample> &samples, QString *error)
{
    if (!isOpen()) {
        setError(error, m_error.isEmpty() ? QStringLiteral("数据库未打开") : m_error);
        return false;
    }
    if (samples.isEmpty()) {
        return true;
    }
    // 一个事务写完一批，避免逐条提交；CSV 镜像在提交后追加。
    if (!m_database.transaction()) {
        setError(error, m_database.lastError().text());
        return false;
    }
    for (const Sample &sample : samples) {
        if (!insertSample(sample, error)) {
            m_database.rollback();
            return false;
        }
    }
    if (!m_database.commit()) {
        setError(error, m_database.lastError().text());
        m_database.rollback();
        return false;
    }
    for (const Sample &sample : samples) {
        QString csvError;
        if (!appendDataCsv(sample, &csvError)) {
            setError(error,
                     QStringLiteral("数据库记录已保存，但 CSV 镜像写入失败：%1")
                         .arg(csvError));
            break;
        }
    }
    return true;
}

bool Storage::addEvents(const QVector<Event> &events, QString *error)
{
    if (!isOpen()) {
        setError(error, m_error.isEmpty() ? QStringLiteral("数据库未打开") : m_error);
        return false;
    }
    QVector<Event> normalized;
    normalized.reserve(events.size());
    for (const Event &event : events) {
        Event actual = event;
        if (actual.timestamp.isEmpty()) {
            actual.timestamp = timestampNow();
        }
        normalized.append(actual);
    }
    if (normalized.isEmpty()) {
        return true;
    }
    if (!m_database.transaction()) {
        setError(error, m_database.lastError().text());
        return false;
    }
    for (const Event &event : normalized) {
        if (!insertEvent(event, error)) {
            m_database.rollback();
            return false;
        }
    }
    if (!m_database.commit()) {
        setError(error, m_database.lastError().text());
        m_database.rollback();
        return false;
    }
    for (const Event &event : normalized) {
        QString csvError;
        if (!appendEventCsv(event, &csvError)) {
            setError(error,
                     QStringLiteral("数据库记录已保存，但 CSV 镜像写入失败：%1")
                         .arg(csvError));
            break;
        }
    }
    return true;
}

int Storage::purgeOlderThan(int days, QString *error, QString *warning)
{
    if (!isOpen()) {
        setError(error, m_error.isEmpty() ? QStringLiteral("数据库未打开") : m_error);
        return 0;
    }
    if (days < 1) {
        days = 1;
    }
    const QDate cutoffDate = QDate::currentDate().addDays(-days);
    const QString cutoff = cutoffDate.toString(Qt::ISODate);
    int deleted = 0;
    for (const QString &table : {QStringLiteral("data_samples"),
                                 QStringLiteral("events")}) {
        // 时间戳是 ISO 文本，timestamp < 'yyyy-MM-dd' 与按日期比较等价，
        // 但可以直接使用 idx_data_time / idx_events_time 索引。
        QSqlQuery query(m_database);
        query.prepare(QStringLiteral("DELETE FROM %1 WHERE timestamp < ?")
                          .arg(table));
        query.addBindValue(cutoff);
        if (!query.exec()) {
            setError(error, queryError(query));
            return deleted;
        }
        deleted += query.numRowsAffected();
    }
    if (!removeExpiredCsv(QDir(m_baseDir).filePath(QStringLiteral("data")),
                          QStringLiteral("data-"), cutoffDate, nullptr)) {
        appendWarning(warning,
                      QStringLiteral("部分过期采样 CSV 未能删除（可能被占用）"));
    }
    if (!removeExpiredCsv(QDir(m_baseDir).filePath(QStringLiteral("logs")),
                          QStringLiteral("events-"), cutoffDate, nullptr)) {
        appendWarning(warning,
                      QStringLiteral("部分过期事件 CSV 未能删除（可能被占用）"));
    }
    if (deleted > 0) {
        // 只做 PASSIVE 检查点：TRUNCATE 会等待读事务释放，在其它连接持锁时
        // 可以阻塞到 busy_timeout（实测约 5.5 秒）并静默返回成功，会拖住采样写入。
        // PASSIVE 不阻塞读者，返回行的第一列表示是否因锁未能完成。
        QSqlQuery checkpoint(m_database);
        if (!checkpoint.exec(QStringLiteral("PRAGMA wal_checkpoint(PASSIVE)"))) {
            appendWarning(warning, QStringLiteral("WAL 检查点执行失败"));
        } else if (checkpoint.next() && checkpoint.value(0).toInt() != 0) {
            appendWarning(warning,
                          QStringLiteral("WAL 检查点被其它连接占用，未完全完成"));
        }
    }
    // 这里刻意不执行 VACUUM：它需要独占锁且可能耗时数秒，会阻塞采样写入
    // （退出时还会让界面等待；GUI 线程写规则也可能撞上 busy_timeout）。
    // WAL 检查点已经把 -wal 收回，删除释放的页会被 SQLite freelist 复用，
    // 文件大小稳定在“90 天数据”的高水位，不会无限增长。需要物理压缩时
    // 可在程序退出后手工执行 VACUUM。
    return deleted;
}

QVector<Rule> Storage::listRules() const
{
    QVector<Rule> result;
    QSqlQuery query(m_database);
    if (!query.exec(QStringLiteral("SELECT * FROM rules ORDER BY id"))) {
        return result;
    }
    while (query.next()) {
        Rule rule;
        rule.id = query.value(QStringLiteral("id")).toInt();
        rule.name = query.value(QStringLiteral("name")).toString();
        rule.enabled = query.value(QStringLiteral("enabled")).toBool();
        rule.channel = query.value(QStringLiteral("channel")).toInt();
        rule.direction = query.value(QStringLiteral("direction")).toString();
        rule.threshold = query.value(QStringLiteral("threshold")).toDouble();
        rule.hysteresis = query.value(QStringLiteral("hysteresis")).toDouble();
        rule.durationMs = query.value(QStringLiteral("duration_ms")).toInt();
        rule.targetType = query.value(QStringLiteral("target_type")).toString();
        rule.targetIndex = query.value(QStringLiteral("target_index")).toInt();
        rule.triggerState = query.value(QStringLiteral("trigger_state")).toBool();
        rule.autoRelease = query.value(QStringLiteral("auto_release")).toBool();
        rule.createdAt = query.value(QStringLiteral("created_at")).toString();
        result.append(rule);
    }
    return result;
}

int Storage::saveRule(Rule rule, QString *error)
{
    if (!isOpen()) {
        setError(error, m_error.isEmpty() ? QStringLiteral("数据库未打开") : m_error);
        return 0;
    }
    QSqlQuery query(m_database);
    const int ruleId = rule.id;
    if (ruleId > 0) {
        query.prepare(QStringLiteral(
            "UPDATE rules SET name=?, enabled=?, channel=?, direction=?,"
            " threshold=?, hysteresis=?, duration_ms=?, target_type=?,"
            " target_index=?, trigger_state=?, auto_release=? WHERE id=?"));
    } else {
        query.prepare(QStringLiteral(
            "INSERT INTO rules(name, enabled, channel, direction, threshold,"
            " hysteresis, duration_ms, target_type, target_index,"
            " trigger_state, auto_release, created_at)"
            " VALUES(?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)"));
    }
    query.addBindValue(rule.name.trimmed());
    query.addBindValue(rule.enabled ? 1 : 0);
    query.addBindValue(rule.channel);
    query.addBindValue(rule.direction);
    query.addBindValue(rule.threshold);
    query.addBindValue(rule.hysteresis);
    query.addBindValue(rule.durationMs);
    query.addBindValue(rule.targetType);
    query.addBindValue(rule.targetIndex);
    query.addBindValue(rule.triggerState ? 1 : 0);
    query.addBindValue(rule.autoRelease ? 1 : 0);
    if (ruleId > 0) {
        query.addBindValue(ruleId);
    } else {
        query.addBindValue(QDateTime::currentDateTime().toString(Qt::ISODate));
    }
    if (!query.exec()) {
        setError(error, queryError(query));
        return 0;
    }
    return ruleId > 0 ? ruleId : query.lastInsertId().toInt();
}

bool Storage::deleteRule(int id, QString *error)
{
    if (!isOpen()) {
        setError(error, m_error.isEmpty() ? QStringLiteral("数据库未打开") : m_error);
        return false;
    }
    QSqlQuery query(m_database);
    query.prepare(QStringLiteral("DELETE FROM rules WHERE id=?"));
    query.addBindValue(id);
    if (!query.exec()) {
        setError(error, queryError(query));
        return false;
    }
    return true;
}

bool Storage::replaceRules(const QVector<Rule> &rules, QString *error)
{
    if (!isOpen()) {
        setError(error, m_error.isEmpty() ? QStringLiteral("数据库未打开") : m_error);
        return false;
    }
    if (!m_database.transaction()) {
        setError(error, m_database.lastError().text());
        return false;
    }

    QSqlQuery remove(m_database);
    if (!remove.exec(QStringLiteral("DELETE FROM rules"))) {
        setError(error, queryError(remove));
        m_database.rollback();
        return false;
    }

    for (const Rule &rule : rules) {
        QSqlQuery insert(m_database);
        if (rule.id > 0) {
            insert.prepare(QStringLiteral(
                "INSERT INTO rules(id, name, enabled, channel, direction,"
                " threshold, hysteresis, duration_ms, target_type,"
                " target_index, trigger_state, auto_release, created_at)"
                " VALUES(?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)"));
            insert.addBindValue(rule.id);
        } else {
            insert.prepare(QStringLiteral(
                "INSERT INTO rules(name, enabled, channel, direction,"
                " threshold, hysteresis, duration_ms, target_type,"
                " target_index, trigger_state, auto_release, created_at)"
                " VALUES(?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)"));
        }
        insert.addBindValue(rule.name.trimmed());
        insert.addBindValue(rule.enabled ? 1 : 0);
        insert.addBindValue(rule.channel);
        insert.addBindValue(rule.direction);
        insert.addBindValue(rule.threshold);
        insert.addBindValue(rule.hysteresis);
        insert.addBindValue(rule.durationMs);
        insert.addBindValue(rule.targetType);
        insert.addBindValue(rule.targetIndex);
        insert.addBindValue(rule.triggerState ? 1 : 0);
        insert.addBindValue(rule.autoRelease ? 1 : 0);
        insert.addBindValue(rule.createdAt.isEmpty()
            ? QDateTime::currentDateTime().toString(Qt::ISODate)
            : rule.createdAt);
        if (!insert.exec()) {
            setError(error, queryError(insert));
            m_database.rollback();
            return false;
        }
    }

    if (!m_database.commit()) {
        setError(error, m_database.lastError().text());
        m_database.rollback();
        return false;
    }
    return true;
}

QVector<DataRow> Storage::queryData(const QString &day,
                                    const QString &deviceId,
                                    int limit,
                                    QString *error) const
{
    QVector<DataRow> result;
    QString sql = QStringLiteral("SELECT * FROM data_samples");
    QStringList clauses;
    QVariantList binds;
    appendDayClause(day, &clauses, &binds);
    if (!deviceId.isEmpty()) {
        clauses.append(QStringLiteral("device_id=?"));
        binds.append(deviceId);
    }
    if (!clauses.isEmpty()) {
        sql += QStringLiteral(" WHERE ") + clauses.join(QStringLiteral(" AND "));
    }
    sql += QStringLiteral(" ORDER BY id DESC LIMIT ?");
    QSqlQuery query(m_database);
    if (!query.prepare(sql)) {
        setError(error, queryError(query));
        return result;
    }
    for (const QVariant &value : binds) {
        query.addBindValue(value);
    }
    query.addBindValue(limit);
    if (!query.exec()) {
        setError(error, queryError(query));
        return result;
    }
    while (query.next()) {
        DataRow row;
        row.timestamp = query.value(QStringLiteral("timestamp")).toString();
        row.deviceId = query.value(QStringLiteral("device_id")).toString();
        row.adcAverages = parseNumberArray(query.value(QStringLiteral("adc_averages")));
        row.adcVoltages = parseNumberArray(query.value(QStringLiteral("adc_voltages")));
        row.inputs = parseBoolArray(query.value(QStringLiteral("input_states")));
        row.outputs = parseBoolArray(query.value(QStringLiteral("output_states")));
        row.commandStates = parseBoolArray(query.value(QStringLiteral("command_states")));
        const QVariant status = query.value(QStringLiteral("status_word"));
        row.statusWord = status.isNull() ? -1 : status.toInt();
        row.valid = query.value(QStringLiteral("valid")).toBool();
        result.append(row);
    }
    return result;
}

QVector<EventRow> Storage::queryEvents(const QString &day,
                                       const QString &deviceId,
                                       int limit,
                                       QString *error) const
{
    QVector<EventRow> result;
    QString sql = QStringLiteral("SELECT * FROM events");
    QStringList clauses;
    QVariantList binds;
    appendDayClause(day, &clauses, &binds);
    if (!deviceId.isEmpty()) {
        clauses.append(QStringLiteral("device_id=?"));
        binds.append(deviceId);
    }
    if (!clauses.isEmpty()) {
        sql += QStringLiteral(" WHERE ") + clauses.join(QStringLiteral(" AND "));
    }
    sql += QStringLiteral(" ORDER BY id DESC LIMIT ?");
    QSqlQuery query(m_database);
    if (!query.prepare(sql)) {
        setError(error, queryError(query));
        return result;
    }
    for (const QVariant &value : binds) {
        query.addBindValue(value);
    }
    query.addBindValue(limit);
    if (!query.exec()) {
        setError(error, queryError(query));
        return result;
    }
    while (query.next()) {
        result.append({
            query.value(QStringLiteral("timestamp")).toString(),
            query.value(QStringLiteral("device_id")).toString(),
            query.value(QStringLiteral("category")).toString(),
            query.value(QStringLiteral("level")).toString(),
            query.value(QStringLiteral("message")).toString(),
        });
    }
    return result;
}

QStringList Storage::listDevices(QString *error) const
{
    QStringList devices;
    QSqlQuery query(m_database);
    if (query.exec(QStringLiteral(
            "SELECT DISTINCT device_id FROM data_samples"
            " UNION SELECT DISTINCT device_id FROM events"
            " ORDER BY device_id"))) {
        while (query.next()) {
            devices.append(query.value(0).toString());
        }
    } else {
        setError(error, queryError(query));
    }
    return devices;
}

int Storage::exportData(const QString &path,
                        const QString &day,
                        const QString &deviceId,
                        QString *error) const
{
    QString sql = QStringLiteral("SELECT * FROM data_samples");
    QStringList clauses;
    QVariantList binds;
    appendDayClause(day, &clauses, &binds);
    if (!deviceId.isEmpty()) {
        clauses.append(QStringLiteral("device_id=?"));
        binds.append(deviceId);
    }
    if (!clauses.isEmpty()) {
        sql += QStringLiteral(" WHERE ") + clauses.join(QStringLiteral(" AND "));
    }
    sql += QStringLiteral(" ORDER BY id");
    QSqlQuery query(m_database);
    if (!query.prepare(sql)) {
        setError(error, queryError(query));
        return -1;
    }
    for (const QVariant &value : binds) {
        query.addBindValue(value);
    }
    if (!query.exec()) {
        setError(error, queryError(query));
        return -1;
    }
    if (!query.next()) {
        setError(error, QStringLiteral("没有可导出的记录"));
        return -1;
    }
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        setError(error, file.errorString());
        return -1;
    }
    file.write("\xEF\xBB\xBF");
    file.write(csvLine({QStringLiteral("timestamp"), QStringLiteral("device_id"),
                        QStringLiteral("adc_averages"), QStringLiteral("adc_voltages"),
                        QStringLiteral("inputs"), QStringLiteral("outputs"),
                        QStringLiteral("commands"), QStringLiteral("status_word"),
                        QStringLiteral("valid")}).toUtf8());
    int count = 0;
    do {
        DataRow row;
        row.timestamp = query.value(QStringLiteral("timestamp")).toString();
        row.deviceId = query.value(QStringLiteral("device_id")).toString();
        row.adcAverages =
            parseNumberArray(query.value(QStringLiteral("adc_averages")));
        row.adcVoltages =
            parseNumberArray(query.value(QStringLiteral("adc_voltages")));
        row.inputs =
            parseBoolArray(query.value(QStringLiteral("input_states")));
        row.outputs =
            parseBoolArray(query.value(QStringLiteral("output_states")));
        row.commandStates =
            parseBoolArray(query.value(QStringLiteral("command_states")));
        const QVariant status = query.value(QStringLiteral("status_word"));
        row.statusWord = status.isNull() ? -1 : status.toInt();
        row.valid = query.value(QStringLiteral("valid")).toBool();
        file.write(csvLine({
            row.timestamp,
            row.deviceId,
            compactArray(row.adcAverages),
            compactArray(row.adcVoltages),
            compactArray(row.inputs),
            compactArray(row.outputs),
            compactArray(row.commandStates),
            row.statusWord < 0 ? QStringLiteral("--")
                               : QStringLiteral("0x%1").arg(row.statusWord, 4, 16,
                                                             QLatin1Char('0')),
            row.valid ? QStringLiteral("1") : QStringLiteral("0"),
        }).toUtf8());
        ++count;
    } while (query.next());
    if (!file.commit()) {
        setError(error, file.errorString());
        return -1;
    }
    return count;
}

int Storage::exportEvents(const QString &path,
                          const QString &day,
                          const QString &deviceId,
                          QString *error) const
{
    QString sql = QStringLiteral("SELECT * FROM events");
    QStringList clauses;
    QVariantList binds;
    appendDayClause(day, &clauses, &binds);
    if (!deviceId.isEmpty()) {
        clauses.append(QStringLiteral("device_id=?"));
        binds.append(deviceId);
    }
    if (!clauses.isEmpty()) {
        sql += QStringLiteral(" WHERE ") + clauses.join(QStringLiteral(" AND "));
    }
    sql += QStringLiteral(" ORDER BY id");
    QSqlQuery query(m_database);
    if (!query.prepare(sql)) {
        setError(error, queryError(query));
        return -1;
    }
    for (const QVariant &value : binds) {
        query.addBindValue(value);
    }
    if (!query.exec()) {
        setError(error, queryError(query));
        return -1;
    }
    if (!query.next()) {
        setError(error, QStringLiteral("没有可导出的记录"));
        return -1;
    }
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        setError(error, file.errorString());
        return -1;
    }
    file.write("\xEF\xBB\xBF");
    file.write(csvLine({QStringLiteral("timestamp"), QStringLiteral("device_id"),
                        QStringLiteral("category"), QStringLiteral("level"),
                        QStringLiteral("message")}).toUtf8());
    int count = 0;
    do {
        const EventRow row{
            query.value(QStringLiteral("timestamp")).toString(),
            query.value(QStringLiteral("device_id")).toString(),
            query.value(QStringLiteral("category")).toString(),
            query.value(QStringLiteral("level")).toString(),
            query.value(QStringLiteral("message")).toString(),
        };
        file.write(csvLine({row.timestamp, row.deviceId, row.category,
                            row.level, row.message}).toUtf8());
        ++count;
    } while (query.next());
    if (!file.commit()) {
        setError(error, file.errorString());
        return -1;
    }
    return count;
}

bool Storage::appendDataCsv(const Sample &sample, QString *error)
{
    const QString date = dayOf(sample.timestamp);
    const QString path = QDir(m_baseDir).filePath(
        QStringLiteral("data/data-%1.csv").arg(date));
    QStringList values{
        sample.timestamp,
        sample.deviceId,
    };
    // 按实际配置的通道数写出：未配置的通道留空，而不是补 0.00，
    // 否则 CSV 里会出现与真实读数无法区分的伪造值。
    for (int i = 0; i < 4; ++i) {
        values.append(i < sample.adcAverages.size()
                          ? QString::number(sample.adcAverages.at(i), 'f', 2)
                          : QString());
    }
    for (int i = 0; i < 4; ++i) {
        values.append(i < sample.adcVoltages.size()
                          ? QString::number(sample.adcVoltages.at(i), 'f', 3)
                          : QString());
    }
    values.append(jsonIntArray(sample.adcRaw));
    values.append(jsonBoolArray(sample.inputs));
    values.append(jsonBoolArray(sample.outputs));
    values.append(jsonBoolArray(sample.commandStates));
    values.append(sample.statusWord < 0 ? QString()
                                       : QString::number(sample.statusWord));
    values.append(sample.valid ? QStringLiteral("1") : QStringLiteral("0"));
    return appendRow(path,
                     {QStringLiteral("timestamp"), QStringLiteral("device_id"),
                      QStringLiteral("adc1_avg"), QStringLiteral("adc2_avg"),
                      QStringLiteral("adc3_avg"), QStringLiteral("adc4_avg"),
                      QStringLiteral("adc1_v"), QStringLiteral("adc2_v"),
                      QStringLiteral("adc3_v"), QStringLiteral("adc4_v"),
                      QStringLiteral("adc_raw"), QStringLiteral("inputs"),
                      QStringLiteral("outputs"), QStringLiteral("commands"),
                      QStringLiteral("status_word"), QStringLiteral("valid")},
                     values,
                     error);
}

bool Storage::appendEventCsv(const Event &event, QString *error)
{
    const QString path = QDir(m_baseDir).filePath(
        QStringLiteral("logs/events-%1.csv").arg(dayOf(event.timestamp)));
    return appendRow(path,
                     {QStringLiteral("timestamp"), QStringLiteral("device_id"),
                      QStringLiteral("category"), QStringLiteral("level"),
                      QStringLiteral("message")},
                     {event.timestamp, event.deviceId, event.category,
                      event.level, event.message},
                     error);
}

bool Storage::appendRow(const QString &path,
                        const QStringList &header,
                        const QStringList &values,
                        QString *error)
{
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Append)) {
        setError(error, file.errorString());
        return false;
    }
    // 以“打开后的实际长度”判断是否写表头；配合单一存储线程（StorageWorker）
    // 串行写入，避免多线程并发时给同一天的文件写两次表头。
    if (file.size() == 0) {
        file.write("\xEF\xBB\xBF");
        file.write(csvLine(header).toUtf8());
    }
    file.write(csvLine(values).toUtf8());
    if (!file.flush()) {
        setError(error, file.errorString());
        return false;
    }
    return true;
}

} // namespace monitor

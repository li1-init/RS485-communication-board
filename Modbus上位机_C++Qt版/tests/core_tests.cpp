#include "core/modbusrtu.h"
#include "core/ruleengine.h"
#include "core/settings.h"
#include "core/storage.h"
#include "core/storageworker.h"

#include <QDir>
#include <QFile>
#include <QJsonObject>
#include <QFuture>
#include <QSignalSpy>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QtTest>
#include <QtConcurrent>

class CoreTests : public QObject {
    Q_OBJECT

private slots:
    void crcAndFrames();
    void requestBounds();
    void simulatorRegisters();
    void simulatorPhysicalInputs();
    void simulatorWrites();
    void simulatorHostDirectOutputs();
    void settingsRoundTrip();
    void settingsMigratesLegacyInputMap();
    void storageRoundTrip();
    void storageMigratesLegacyColumns();
    void storagePurgesEventCsv();
    void storageReplacesRulesAtomically();
    void storageExportsWhileWriting();
    void ruleDurationAndRelease();
    void ruleReleaseFailureRemainsFaulted();
    void ruleOwnedOutputsTrackReleaseState();
    void ruleOwnershipPreventsConflict();
    void ruleManualOverrideIsReapplied();
    void settingsNormalizesAdcRequestLimit();
    // 本轮修复的回归测试
    void ruleConflictRecoversAfterOwnerReleased();
    void ruleTriggerFailureRetriesWhileConditionHolds();
    void ruleFaultEventsAreRateLimited();
    void ruleFaultKindChangeIsReportedImmediately();
    void ruleRetriesSurviveClockRollback();
    void ruleTargetChangeReleasesStaleOwnership();
    void settingsRequiresSerialReopen();
    void settingsCorruptConfigIsBackedUp();
    void storageBatchWriteAndDayRange();
    void storagePurgeKeepsRecentRows();
    void storageWorkerFlushesBatch();
};

void CoreTests::crcAndFrames()
{
    const QByteArray request =
        monitor::readHoldingRegisters(1, 0, 2);
    QCOMPARE(request.size(), 8);
    QCOMPARE(static_cast<unsigned char>(request.at(0)), 1);
    QCOMPARE(static_cast<unsigned char>(request.at(1)), 3);
    const QByteArray q[] = {QByteArray::fromHex("010300000002C40B")};
    QCOMPARE(request, q[0]);
    QVERIFY(monitor::checkFrame(request).size() == 6);
}

void CoreTests::requestBounds()
{
    // Qt 6.10 起 QVERIFY_EXCEPTION_THROWN 已废弃，改用 QVERIFY_THROWS_EXCEPTION。
    QVERIFY_THROWS_EXCEPTION(std::invalid_argument,
                             monitor::readHoldingRegisters(1, 65535, 2));
    QVERIFY_THROWS_EXCEPTION(std::invalid_argument,
                             monitor::readCoils(1, 65535, 2));
    const QByteArray request = monitor::readCoils(1, 0, 2000);
    QCOMPARE(request.size(), 8);
}

void CoreTests::simulatorRegisters()
{
    monitor::SimulatorSerial simulator(1);
    simulator.resetInputBuffer();
    simulator.write(monitor::readInputRegisters(1, 0, 5));
    const QByteArray response = simulator.read(64);
    const QVector<quint16> regs =
        monitor::parseRegisterResponse(response, 5, 1, 4);
    QCOMPARE(regs.size(), 5);
    QVERIFY(regs.first() >= 0 && regs.first() <= 1023);
}

void CoreTests::simulatorPhysicalInputs()
{
    monitor::SimulatorSerial simulator(1);
    simulator.write(monitor::readDiscreteInputs(1, 12, 12));
    const QVector<bool> bits = monitor::parseBitResponse(
        simulator.read(64), 12, 1, 2);
    QCOMPARE(bits.size(), 12);
    int active = 0;
    for (bool value : bits) {
        if (value) {
            ++active;
        }
    }
    QVERIFY(active > 0);
}

void CoreTests::simulatorWrites()
{
    monitor::SimulatorSerial simulator(1);
    const QByteArray request = monitor::writeSingleCoil(1, 12, true);
    simulator.write(request);
    const QByteArray response = simulator.read(64);
    QVERIFY(monitor::parseWriteSingleCoilResponse(request, response, 1));
    simulator.write(monitor::readCoils(1, 12, 1));
    QVERIFY(monitor::parseBitResponse(simulator.read(64), 1, 1, 1).first());
}

void CoreTests::simulatorHostDirectOutputs()
{
    monitor::SimulatorSerial simulator(1);
    for (int address = 0; address < 4; ++address) {
        const QByteArray onRequest = monitor::writeSingleCoil(1, address, true);
        simulator.write(onRequest);
        QVERIFY(monitor::parseWriteSingleCoilResponse(
            onRequest, simulator.read(64), 1));

        simulator.write(monitor::readCoils(1, address, 1));
        QVERIFY(monitor::parseBitResponse(
            simulator.read(64), 1, 1, 1).first());

        const QByteArray offRequest = monitor::writeSingleCoil(1, address, false);
        simulator.write(offRequest);
        QVERIFY(monitor::parseWriteSingleCoilResponse(
            offRequest, simulator.read(64), 1));

        simulator.write(monitor::readCoils(1, address, 1));
        QVERIFY(!monitor::parseBitResponse(
            simulator.read(64), 1, 1, 1).first());
    }
}

void CoreTests::settingsRoundTrip()
{
    const monitor::Settings defaults = monitor::Settings::defaults();
    QCOMPARE(defaults.directOutputAddress, 0);
    QCOMPARE(defaults.directOutputCount, 4);
    QVERIFY(defaults.controlOnlyMode);
    QJsonObject alternateDirectMap = defaults.toJson();
    alternateDirectMap.insert(QStringLiteral("direct_output_address"), 20);
    alternateDirectMap.insert(QStringLiteral("direct_output_count"), 2);
    const monitor::Settings fixedDirectMap =
        monitor::Settings::fromJson(alternateDirectMap);
    QCOMPARE(fixedDirectMap.directOutputAddress, 0);
    QCOMPARE(fixedDirectMap.directOutputCount, 4);

    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    monitor::SettingsStore store(temp.path());
    monitor::Settings settings = monitor::Settings::defaults();
    settings.pollMs = 4321;
    settings.commandAddress = 77;
    settings.controlOnlyMode = false;
    settings.inputNames[0] = QStringLiteral("测试名称");
    QString error;
    QVERIFY2(store.save(settings, &error), error.toUtf8().constData());
    const monitor::Settings actual = store.load();
    QCOMPARE(actual.pollMs, 4321);
    QCOMPARE(actual.commandAddress, 77);
    QCOMPARE(actual.directOutputCount, 4);
    QVERIFY(!actual.controlOnlyMode);
    QCOMPARE(actual.inputNames.first(), QStringLiteral("测试名称"));
}

void CoreTests::settingsMigratesLegacyInputMap()
{
    const monitor::Settings defaults = monitor::Settings::defaults();
    QCOMPARE(defaults.inputAddress, 12);
    QCOMPARE(defaults.configVersion, 3);

    QJsonObject legacy = defaults.toJson();
    legacy.insert(QStringLiteral("config_version"), 2);
    legacy.insert(QStringLiteral("input_address"), 0);
    const monitor::Settings migrated = monitor::Settings::fromJson(legacy);
    QCOMPARE(migrated.configVersion, 3);
    QCOMPARE(migrated.inputAddress, 12);
    QCOMPARE(migrated.inputNames.first(), QStringLiteral("隔离输入 1"));
}

void CoreTests::storageRoundTrip()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    monitor::Storage storage(temp.path());
    QVERIFY2(storage.isOpen(), storage.errorString().toUtf8().constData());
    monitor::Sample sample;
    sample.timestamp = QStringLiteral("2026-11-14T12:00:00.000");
    sample.deviceId = QStringLiteral("DEMO/1");
    sample.adcRaw = {350, 351, 352, 353, 354};
    sample.adcSamples = 5;
    sample.adcAverages = {352.0};
    sample.adcVoltages = {1.72};
    sample.adcValid = {true};
    sample.inputs = {true, false, true};
    sample.outputs = {false, true};
    sample.commandStates = {true};
    sample.statusWord = 0x55;
    QString error;
    QVERIFY2(storage.addSample(sample, &error), error.toUtf8().constData());
    const monitor::DataRow row =
        storage.queryData(QStringLiteral("2026-11-14")).first();
    QCOMPARE(row.deviceId, QStringLiteral("DEMO/1"));
    QCOMPARE(row.adcAverages.first(), 352.0);
    QCOMPARE(row.inputs, QVector<bool>({true, false, true}));
    QVERIFY(QFile::exists(temp.path() + QStringLiteral("/data/data-2026-11-14.csv")));

    monitor::Event event;
    event.deviceId = QStringLiteral("DEMO/1");
    event.timestamp = QStringLiteral("2026-11-14T12:00:01.000");
    event.category = QStringLiteral("system");
    event.level = QStringLiteral("info");
    event.message = QStringLiteral("测试事件");
    QVERIFY2(storage.addEvent(event, &error), error.toUtf8().constData());
    const auto events = storage.queryEvents();
    QCOMPARE(events.size(), 1);
    QCOMPARE(events.first().message, QStringLiteral("测试事件"));
}

void CoreTests::storageMigratesLegacyColumns()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    const QString databasePath =
        temp.path() + QStringLiteral("/modbus_monitor.db");
    const QString connectionName = QStringLiteral("legacy_schema_test");
    {
        QSqlDatabase database =
            QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"),
                                      connectionName);
        database.setDatabaseName(databasePath);
        QVERIFY(database.open());
        QSqlQuery query(database);
        QVERIFY(query.exec(QStringLiteral(
            "CREATE TABLE rules ("
            "id INTEGER PRIMARY KEY AUTOINCREMENT,"
            "name TEXT NOT NULL, enabled INTEGER NOT NULL DEFAULT 1,"
            "channel INTEGER NOT NULL, direction TEXT NOT NULL,"
            "threshold REAL NOT NULL, hysteresis REAL NOT NULL DEFAULT 0,"
            "duration_ms INTEGER NOT NULL DEFAULT 0,"
            "target_type TEXT NOT NULL, target_index INTEGER NOT NULL)")));
        QVERIFY(query.exec(QStringLiteral(
            "CREATE TABLE data_samples ("
            "id INTEGER PRIMARY KEY AUTOINCREMENT,"
            "device_id TEXT NOT NULL, timestamp TEXT NOT NULL,"
            "adc_raw TEXT NOT NULL, adc_averages TEXT NOT NULL,"
            "adc_voltages TEXT NOT NULL, input_states TEXT NOT NULL,"
            "output_states TEXT NOT NULL)")));
        database.close();
    }
    QSqlDatabase::removeDatabase(connectionName);

    monitor::Storage storage(temp.path());
    QVERIFY2(storage.isOpen(), storage.errorString().toUtf8().constData());
    monitor::Sample sample;
    sample.timestamp = QStringLiteral("2026-11-16T12:00:00.000");
    sample.deviceId = QStringLiteral("LEGACY/1");
    sample.adcRaw = {100};
    sample.adcSamples = 1;
    sample.adcAverages = {100.0};
    sample.adcVoltages = {0.5};
    sample.inputs = {false};
    sample.outputs = {false};
    sample.commandStates = {false};
    QString error;
    QVERIFY2(storage.addSample(sample, &error), error.toUtf8().constData());
    QCOMPARE(storage.queryData(QStringLiteral("2026-11-16")).size(), 1);
}

void CoreTests::storagePurgesEventCsv()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    monitor::Storage storage(temp.path());
    QVERIFY2(storage.isOpen(), storage.errorString().toUtf8().constData());

    const QDate oldDate = QDate::currentDate().addDays(-100);
    monitor::Event event;
    event.deviceId = QStringLiteral("DEMO/1");
    event.timestamp = oldDate.toString(Qt::ISODate)
        + QStringLiteral("T12:00:00.000");
    event.category = QStringLiteral("system");
    event.level = QStringLiteral("info");
    event.message = QStringLiteral("old");
    QString error;
    QVERIFY2(storage.addEvent(event, &error), error.toUtf8().constData());
    const QString csvPath = temp.path()
        + QStringLiteral("/logs/events-%1.csv")
              .arg(oldDate.toString(Qt::ISODate));
    QVERIFY(QFile::exists(csvPath));

    QVERIFY(storage.purgeOlderThan(90, &error) >= 1);
    QVERIFY2(error.isEmpty(), error.toUtf8().constData());
    QVERIFY(!QFile::exists(csvPath));
}

void CoreTests::storageReplacesRulesAtomically()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    monitor::Storage storage(temp.path());
    QVERIFY2(storage.isOpen(), storage.errorString().toUtf8().constData());

    monitor::Rule first;
    first.name = QStringLiteral("first");
    first.channel = 1;
    first.threshold = 100;
    monitor::Rule second = first;
    second.name = QStringLiteral("second");
    second.threshold = 200;
    QString error;
    QVERIFY(storage.saveRule(first, &error) > 0);
    QVERIFY(storage.saveRule(second, &error) > 0);
    const QVector<monitor::Rule> snapshot = storage.listRules();
    QCOMPARE(snapshot.size(), 2);

    monitor::Rule changed = snapshot.at(1);
    changed.threshold = 999;
    QVERIFY(storage.saveRule(changed, &error) > 0);
    QVERIFY2(storage.replaceRules(snapshot, &error),
             error.toUtf8().constData());

    const QVector<monitor::Rule> restored = storage.listRules();
    QCOMPARE(restored.size(), snapshot.size());
    for (int index = 0; index < restored.size(); ++index) {
        QCOMPARE(restored.at(index).id, snapshot.at(index).id);
        QCOMPARE(restored.at(index).name, snapshot.at(index).name);
        QCOMPARE(restored.at(index).threshold, snapshot.at(index).threshold);
    }
}

void CoreTests::storageExportsWhileWriting()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    monitor::Storage writer(temp.path());
    QVERIFY2(writer.isOpen(), writer.errorString().toUtf8().constData());

    monitor::Sample sample;
    sample.timestamp = QStringLiteral("2026-11-15T12:00:00.000");
    sample.deviceId = QStringLiteral("DEMO/1");
    sample.adcRaw = {100};
    sample.adcSamples = 1;
    sample.adcAverages = {100.0};
    sample.adcVoltages = {0.5};
    sample.adcValid = {true};
    sample.inputs = {true};
    sample.outputs = {false};
    sample.commandStates = {false};
    sample.statusWord = 0;
    QString error;
    QVERIFY(writer.addSample(sample, &error));

    const QString exportPath =
        temp.path() + QStringLiteral("/parallel-export.csv");
    const QString directory = temp.path();
    QFuture<QPair<int, QString>> exportFuture = QtConcurrent::run(
        [directory, exportPath] {
            monitor::Storage reader(directory);
            QString exportError;
            const int count = reader.exportData(
                exportPath, QStringLiteral("2026-11-15"), {}, &exportError);
            return qMakePair(count, exportError);
        });

    for (int index = 0; index < 100; ++index) {
        sample.adcRaw = {static_cast<quint16>(index)};
        QVERIFY2(writer.addSample(sample, &error),
                 error.toUtf8().constData());
    }
    exportFuture.waitForFinished();
    const auto result = exportFuture.result();
    QVERIFY2(result.first > 0, result.second.toUtf8().constData());
    QVERIFY2(result.second.isEmpty(), result.second.toUtf8().constData());
}

void CoreTests::ruleDurationAndRelease()
{
    monitor::RuleEngine engine;
    monitor::Settings settings = monitor::Settings::defaults();
    monitor::Rule rule;
    rule.id = 1;
    rule.name = QStringLiteral("阈值规则");
    rule.channel = 1;
    rule.threshold = 300;
    rule.durationMs = 1000;
    rule.targetIndex = 0;
    QVector<QPair<int, bool>> writes;
    const auto write = [&writes](int address, bool state, int) {
        writes.append({address, state});
        return true;
    };
    const auto eventSink = [](const QString &, const QString &) {};
    QHash<int, monitor::RulePublicState> states =
        engine.evaluate({rule}, {350.0}, 1000, settings, write, eventSink, {true});
    QVERIFY(writes.isEmpty());
    states = engine.evaluate({rule}, {350.0}, 2100, settings, write, eventSink, {true});
    QCOMPARE(writes.size(), 1);
    QVERIFY(writes.first().second);
    QCOMPARE(states.value(1).label, QStringLiteral("已触发"));

    states = engine.evaluate({rule}, {200.0}, 2200, settings, write, eventSink, {true});
    QCOMPARE(writes.size(), 2);
    QVERIFY(!writes.last().second);
    QCOMPARE(states.value(1).label, QStringLiteral("等待"));
}

void CoreTests::ruleReleaseFailureRemainsFaulted()
{
    monitor::RuleEngine engine;
    monitor::Settings settings = monitor::Settings::defaults();
    monitor::Rule rule;
    rule.id = 7;
    rule.name = QStringLiteral("释放失败");
    rule.channel = 1;
    rule.threshold = 300;
    rule.durationMs = 0;
    rule.targetIndex = 0;

    int writes = 0;
    const auto write = [&writes](int, bool, int) {
        ++writes;
        return writes == 1 || writes >= 3;
    };
    const auto eventSink = [](const QString &, const QString &) {};

    engine.evaluate({rule}, {350.0}, 1000, settings, write, eventSink, {true});
    auto states = engine.evaluate(
        {rule}, {200.0}, 1100, settings, write, eventSink, {true});
    QCOMPARE(writes, 2);
    QCOMPARE(states.value(rule.id).label, QStringLiteral("故障"));
    QVERIFY(!states.value(rule.id).fault.isEmpty());

    states = engine.evaluate(
        {rule}, {200.0}, 1200, settings, write, eventSink, {true});
    QCOMPARE(writes, 3);
    QCOMPARE(states.value(rule.id).label, QStringLiteral("等待"));
    QVERIFY(states.value(rule.id).fault.isEmpty());
}

void CoreTests::ruleOwnedOutputsTrackReleaseState()
{
    monitor::RuleEngine engine;
    monitor::Settings settings = monitor::Settings::defaults();
    monitor::Rule rule;
    rule.id = 8;
    rule.name = QStringLiteral("反向规则");
    rule.channel = 1;
    rule.threshold = 300;
    rule.durationMs = 0;
    rule.targetIndex = 0;
    rule.triggerState = false;

    QVector<QPair<int, bool>> writes;
    const auto write = [&writes](int address, bool state, int) {
        writes.append({address, state});
        return true;
    };
    const auto eventSink = [](const QString &, const QString &) {};
    engine.evaluate({rule}, {350.0}, 1000, settings, write, eventSink, {true});
    QCOMPARE(writes.size(), 1);
    QVERIFY(!writes.first().second);
    const auto owned = engine.ownedOutputs();
    QVERIFY(owned.contains(settings.commandAddress));
    QVERIFY(owned.value(settings.commandAddress));

    engine.evaluate({rule}, {100.0}, 1100, settings, write, eventSink, {true});
    QCOMPARE(writes.size(), 2);
    QVERIFY(writes.last().second);
    QVERIFY(engine.ownedOutputs().isEmpty());
}

void CoreTests::ruleOwnershipPreventsConflict()
{
    monitor::RuleEngine engine;
    monitor::Settings settings = monitor::Settings::defaults();
    monitor::Rule first;
    first.id = 1;
    first.name = QStringLiteral("R1");
    first.channel = 1;
    first.threshold = 100;
    first.targetIndex = 0;
    monitor::Rule second = first;
    second.id = 2;
    second.name = QStringLiteral("R2");
    int writes = 0;
    QStringList warnings;
    const auto write = [&writes](int, bool, int) {
        ++writes;
        return true;
    };
    const auto warning = [&warnings](const QString &, const QString &message) {
        warnings.append(message);
    };
    const auto states = engine.evaluate(
        {first, second}, {200.0}, 0, settings, write, warning, {true});
    QCOMPARE(writes, 1);
    QCOMPARE(states.value(2).label, QStringLiteral("故障"));
    QCOMPARE(warnings.size(), 2);
}

void CoreTests::ruleManualOverrideIsReapplied()
{
    monitor::RuleEngine engine;
    monitor::Settings settings = monitor::Settings::defaults();
    monitor::Rule rule;
    rule.id = 10;
    rule.name = QStringLiteral("人工覆盖");
    rule.channel = 1;
    rule.threshold = 100;
    rule.durationMs = 0;

    QVector<QPair<int, bool>> writes;
    const auto write = [&writes](int address, bool state, int) {
        writes.append({address, state});
        return true;
    };
    const auto eventSink = [](const QString &, const QString &) {};

    engine.evaluate({rule}, {200.0}, 1000, settings, write, eventSink, {true});
    QCOMPARE(writes.size(), 1);
    engine.noteManualWrite(settings.commandAddress);
    engine.evaluate({rule}, {200.0}, 1100, settings, write, eventSink, {true});
    QCOMPARE(writes.size(), 2);
    QVERIFY(writes.last().second);
}

void CoreTests::settingsNormalizesAdcRequestLimit()
{
    QJsonObject object = monitor::Settings::defaults().toJson();
    object.insert(QStringLiteral("adc_channel_count"), 4);
    object.insert(QStringLiteral("adc_samples_per_channel"), 32);
    object.insert(QStringLiteral("adc_status_register"), true);

    const monitor::Settings settings = monitor::Settings::fromJson(object);
    QCOMPARE(settings.adcChannelCount, 4);
    QCOMPARE(settings.adcSamplesPerChannel, 31);
    QVERIFY(settings.adcChannelCount * settings.adcSamplesPerChannel
                + (settings.adcStatusRegister ? 1 : 0)
            <= 125);
}

// 规则一旦因目标冲突进入故障态，冲突消失后必须能自愈并真正动作，
// 而不是只要被测量持续超阈值就永远停在“故障”。
void CoreTests::ruleConflictRecoversAfterOwnerReleased()
{
    monitor::RuleEngine engine;
    const monitor::Settings settings = monitor::Settings::defaults();
    monitor::Rule first;
    first.id = 1;
    first.name = QStringLiteral("R1");
    first.channel = 1;
    first.threshold = 100;
    first.durationMs = 0;
    first.targetIndex = 0;
    monitor::Rule second = first;
    second.id = 2;
    second.name = QStringLiteral("R2");

    QVector<QPair<int, bool>> writes;
    const auto write = [&writes](int address, bool state, int) {
        writes.append({address, state});
        return true;
    };
    const auto eventSink = [](const QString &, const QString &) {};

    const QHash<int, monitor::RulePublicState> conflict =
        engine.evaluate({first, second}, {200.0}, 0, settings, write,
                        eventSink, {true});
    QCOMPARE(writes.size(), 1);
    QCOMPARE(conflict.value(2).label, QStringLiteral("故障"));

    // R1 被删除（冲突消失），条件依然成立。
    engine.evaluate({second}, {200.0}, 1000, settings, write, eventSink, {true});
    const QHash<int, monitor::RulePublicState> recovered =
        engine.evaluate({second}, {200.0}, 7000, settings, write, eventSink, {true});
    QCOMPARE(writes.size(), 2);
    QVERIFY(writes.last().second);
    QVERIFY(recovered.value(2).fault.isEmpty());
    QCOMPARE(recovered.value(2).label, QStringLiteral("已触发"));
}

// 触发写入失败后，只要条件持续成立也必须定时重试，否则安全联锁永远不动作。
void CoreTests::ruleTriggerFailureRetriesWhileConditionHolds()
{
    monitor::RuleEngine engine;
    const monitor::Settings settings = monitor::Settings::defaults();
    monitor::Rule rule;
    rule.id = 3;
    rule.name = QStringLiteral("重试");
    rule.channel = 1;
    rule.threshold = 100;
    rule.durationMs = 0;
    rule.targetIndex = 0;

    int attempts = 0;
    const auto write = [&attempts](int, bool, int) {
        ++attempts;
        return attempts > 1;
    };
    const auto eventSink = [](const QString &, const QString &) {};

    engine.evaluate({rule}, {200.0}, 0, settings, write, eventSink, {true});
    QCOMPARE(attempts, 1);
    const QHash<int, monitor::RulePublicState> states =
        engine.evaluate({rule}, {200.0}, 6000, settings, write, eventSink, {true});
    QVERIFY(attempts >= 2);
    QVERIFY(states.value(3).fault.isEmpty());
    QVERIFY(engine.ownedOutputs().contains(settings.commandAddress));
}

// 故障重试不能变成事件刷屏：同一规则的故障事件最多每 60 秒一条。
void CoreTests::ruleFaultEventsAreRateLimited()
{
    monitor::RuleEngine engine;
    const monitor::Settings settings = monitor::Settings::defaults();
    monitor::Rule rule;
    rule.id = 4;
    rule.name = QStringLiteral("一直失败");
    rule.channel = 1;
    rule.threshold = 100;
    rule.durationMs = 0;
    rule.targetIndex = 0;

    int attempts = 0;
    const auto write = [&attempts](int, bool, int) {
        ++attempts;
        return false;
    };
    QStringList events;
    const auto sink = [&events](const QString &level, const QString &message) {
        events.append(level + QLatin1Char(':') + message);
    };

    engine.evaluate({rule}, {200.0}, 0, settings, write, sink, {true});
    QCOMPARE(attempts, 1);
    QCOMPARE(events.size(), 1); // 首次故障立即上报

    engine.evaluate({rule}, {200.0}, 6000, settings, write, sink, {true});
    QCOMPARE(attempts, 2);      // 仍然按 5 秒间隔重试
    QCOMPARE(events.size(), 1); // 但 60 秒内不重复写事件

    engine.evaluate({rule}, {200.0}, 70000, settings, write, sink, {true});
    QCOMPARE(attempts, 3);
    QCOMPARE(events.size(), 2); // 超过 60 秒后再上报一条
}

// 故障类型变化（warning→error）必须立即上报，不能被上一条的 60 秒限流吞掉。
void CoreTests::ruleFaultKindChangeIsReportedImmediately()
{
    monitor::RuleEngine engine;
    const monitor::Settings settings = monitor::Settings::defaults();
    monitor::Rule first;
    first.id = 1;
    first.name = QStringLiteral("R1");
    first.channel = 1;
    first.threshold = 100;
    first.durationMs = 0;
    first.targetIndex = 0;
    monitor::Rule second = first;
    second.id = 2;
    second.name = QStringLiteral("R2");

    int attempts = 0;
    const auto write = [&attempts](int, bool, int) {
        ++attempts;
        return attempts > 2;
    };
    QStringList events;
    const auto sink = [&events](const QString &level, const QString &message) {
        events.append(level + QLatin1Char(':') + message);
    };

    engine.evaluate({first, second}, {200.0}, 0, settings, write, sink, {true});
    const int afterConflict = events.size();
    QVERIFY(afterConflict > 0);

    // 冲突方消失，但这次写入失败 -> 故障从“目标冲突(warning)”变成“写入未确认(error)”
    engine.evaluate({second}, {200.0}, 1000, settings, write, sink, {true});
    QVERIFY(events.size() > afterConflict);
    QVERIFY(events.last().startsWith(QStringLiteral("error:")));
}

// 墙钟被回拨（NTP 校时/手工改时间）后，规则故障重试不能永久停摆。
void CoreTests::ruleRetriesSurviveClockRollback()
{
    monitor::RuleEngine engine;
    const monitor::Settings settings = monitor::Settings::defaults();
    monitor::Rule rule;
    rule.id = 5;
    rule.name = QStringLiteral("时钟回拨");
    rule.channel = 1;
    rule.threshold = 100;
    rule.durationMs = 0;
    rule.targetIndex = 0;

    int attempts = 0;
    const auto write = [&attempts](int, bool, int) {
        ++attempts;
        return false;
    };
    const auto sink = [](const QString &, const QString &) {};

    engine.evaluate({rule}, {200.0}, 100000, settings, write, sink, {true});
    QCOMPARE(attempts, 1);
    // 时间倒退到 5000：应重新武装时间戳并继续重试
    engine.evaluate({rule}, {200.0}, 5000, settings, write, sink, {true});
    QCOMPARE(attempts, 2);
}

// 参数变化导致规则目标地址改变时，必须释放旧地址的占用，
// 否则旧地址会被永久占用，指向它的新规则一直显示“故障”。
void CoreTests::ruleTargetChangeReleasesStaleOwnership()
{
    monitor::RuleEngine engine;
    const monitor::Settings settings = monitor::Settings::defaults();
    monitor::Rule first;
    first.id = 1;
    first.name = QStringLiteral("R1");
    first.channel = 1;
    first.threshold = 100;
    first.durationMs = 0;
    first.targetIndex = 0; // commandAddress + 0
    monitor::Rule second = first;
    second.id = 2;
    second.name = QStringLiteral("R2");
    second.targetIndex = 1; // commandAddress + 1

    int writes = 0;
    const auto write = [&writes](int, bool, int) {
        ++writes;
        return true;
    };
    const auto sink = [](const QString &, const QString &) {};

    engine.evaluate({first}, {200.0}, 0, settings, write, sink, {true});
    QCOMPARE(writes, 1);
    QVERIFY(engine.ownedOutputs().contains(settings.commandAddress));

    // 命令线圈基地址 12 -> 11：R1 的绝对地址随之变化
    monitor::Settings moved = settings;
    moved.commandAddress = settings.commandAddress - 1;
    const QHash<int, monitor::RulePublicState> states =
        engine.evaluate({first, second}, {200.0}, 1000, moved, write, sink, {true});
    // R2 的目标是旧地址（11+1=12），必须不再报“已被占用”
    QVERIFY(states.value(2).fault.isEmpty());
    QVERIFY(engine.ownedOutputs().contains(settings.commandAddress));
    QVERIFY(engine.ownedOutputs().contains(moved.commandAddress));
    QCOMPARE(writes, 3);
}

void CoreTests::settingsRequiresSerialReopen(){
    const monitor::Settings base = monitor::Settings::defaults();
    monitor::Settings local = base;
    local.pollMs = 500;
    local.adcChannelCount = 2;
    local.commandCount = 3;
    local.inputNames = QStringList{QStringLiteral("a")};
    QVERIFY(!monitor::requiresSerialReopen(base, local));

    monitor::Settings serial = base;
    serial.baudrate = 19200;
    QVERIFY(monitor::requiresSerialReopen(base, serial));

    monitor::Settings port = base;
    port.port = QStringLiteral("COM7");
    QVERIFY(monitor::requiresSerialReopen(base, port));
}

// 损坏的 config.json 必须被备份，且绝不能静默回退默认值后又被覆盖。
void CoreTests::settingsCorruptConfigIsBackedUp()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path =
        QDir(dir.path()).filePath(QStringLiteral("config.json"));
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write("{ this is not valid json ");
    file.close();

    monitor::SettingsStore store(dir.path());
    QString warning;
    const monitor::Settings settings = store.load(&warning);
    QVERIFY(!warning.isEmpty());
    QVERIFY(QFile::exists(path + QStringLiteral(".bad")));
    QVERIFY(!QFile::exists(path));
    QCOMPARE(settings.baudrate, monitor::Settings::defaults().baudrate);
}

void CoreTests::storageBatchWriteAndDayRange()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    monitor::Storage storage(dir.path());
    QVERIFY(storage.isOpen());

    monitor::Sample first;
    first.timestamp = QStringLiteral("2026-11-15T23:59:59.999");
    first.deviceId = QStringLiteral("COM1/1");
    first.adcAverages = {1.0};
    first.adcVoltages = {0.1};
    monitor::Sample second = first;
    second.timestamp = QStringLiteral("2026-11-16T00:00:00.001");

    QString error;
    QVERIFY2(storage.addSamples({first, second}, &error),
             error.toUtf8().constData());
    // 日期过滤必须是半开区间：相邻两天不能互相串数据。
    QCOMPARE(storage.queryData(QStringLiteral("2026-11-15")).size(), 1);
    QCOMPARE(storage.queryData(QStringLiteral("2026-11-16")).size(), 1);
    QCOMPARE(storage.queryData().size(), 2);
    QCOMPARE(storage.queryData(QStringLiteral("2026-11-16")).first().timestamp,
             second.timestamp);

    QFile csv(QDir(dir.path()).filePath(QStringLiteral("data/data-2026-11-15.csv")));
    QVERIFY(csv.open(QIODevice::ReadOnly));
    const QString text = QString::fromUtf8(csv.readAll());
    QCOMPARE(text.count(QStringLiteral("adc1_avg")), 1);
}

void CoreTests::storagePurgeKeepsRecentRows()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    monitor::Storage storage(dir.path());
    QVERIFY(storage.isOpen());

    monitor::Sample old;
    old.timestamp = QStringLiteral("2000-01-01T00:00:00.000");
    old.deviceId = QStringLiteral("COM1/1");
    monitor::Sample fresh;
    fresh.timestamp = monitor::timestampNow();
    fresh.deviceId = QStringLiteral("COM1/1");

    QString error;
    QVERIFY2(storage.addSamples({old, fresh}, &error), error.toUtf8().constData());
    QString warning;
    QCOMPARE(storage.purgeOlderThan(90, &error, &warning), 1);
    QCOMPARE(storage.queryData().size(), 1);
    QCOMPARE(storage.queryData().first().timestamp, fresh.timestamp);
}

// 单一存储线程：批量提交后一次 flush 落库，且不应产生任何错误上报。
void CoreTests::storageWorkerFlushesBatch()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    monitor::StorageWorker worker(dir.path());
    QSignalSpy readySpy(&worker, &monitor::StorageWorker::storageReady);
    QSignalSpy problemSpy(&worker, &monitor::StorageWorker::storageProblem);
    worker.start();
    QCOMPARE(readySpy.count(), 1);
    QCOMPARE(readySpy.first().at(0).toBool(), true);

    monitor::Sample sample;
    sample.timestamp = monitor::timestampNow();
    sample.deviceId = QStringLiteral("COM9/1");
    worker.submitSample(sample);
    worker.submitSample(sample);

    monitor::Event event;
    event.deviceId = sample.deviceId;
    event.category = QStringLiteral("test");
    event.level = QStringLiteral("info");
    event.message = QStringLiteral("hello");
    worker.submitEvent(event);
    worker.submitEvent(event);
    worker.flush();
    QCOMPARE(problemSpy.count(), 0);

    monitor::Storage reader(dir.path());
    QVERIFY(reader.isOpen());
    QCOMPARE(reader.queryData().size(), 2);
    QCOMPARE(reader.queryEvents().size(), 2);
    worker.shutdown();
}

QTEST_GUILESS_MAIN(CoreTests)

#include "core_tests.moc"

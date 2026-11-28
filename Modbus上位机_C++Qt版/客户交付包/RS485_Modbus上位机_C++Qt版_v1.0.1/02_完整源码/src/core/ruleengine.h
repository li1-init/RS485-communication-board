#pragma once

#include "core/storage.h"
#include "core/settings.h"

#include <QHash>
#include <QString>
#include <QVector>

#include <functional>

namespace monitor {

struct RuleState {
    int ruleId = 0;
    QString label = QStringLiteral("等待");
    bool active = false;
    QString fault;
    QString lastAction;
    int targetAddress = -1;
    bool releaseState = false;
    qint64 activeSinceMs = -1;
    bool dispatched = false;
    // 上次尝试 dispatch 的时间（毫秒）；用于故障态下按固定间隔重试，
    // 避免一次失败后规则永久锁死。
    qint64 lastAttemptMs = -1;
    // 当前 fault 是否由“目标已被其它规则占用”引起：
    // 冲突方释放后可立即自愈，无需等待重试间隔。
    bool conflictFault = false;
    // 上次上报故障事件的时间：故障态会按 5 秒重试，若每次失败都写事件，
    // 一条永远失败的规则会往日志/数据库里灌进上万条记录。
    qint64 lastFaultEventMs = -1;
};

struct RulePublicState {
    QString label;
    bool active = false;
    QString fault;
    QString lastAction;
};

using RuleWriteCallback = std::function<bool(int address, bool state, int ruleId)>;
using RuleEventCallback = std::function<void(const QString &level,
                                             const QString &message)>;

class RuleEngine {
public:
    void reset();
    QHash<int, RulePublicState> evaluate(
        const QVector<Rule> &rules,
        const QVector<double> &averages,
        qint64 nowMs,
        const Settings &settings,
        const RuleWriteCallback &writeAction,
        const RuleEventCallback &emitEvent,
        const QVector<bool> &validChannels = {});
    QHash<int, bool> ownedOutputs() const;
    void noteManualWrite(int address);

private:
    RuleState &stateFor(int ruleId);
    bool dispatch(const Rule &rule,
                  RuleState &state,
                  const RuleWriteCallback &writeAction,
                  const RuleEventCallback &emitEvent,
                  bool trigger);
    void releaseOwner(RuleState &state);
    bool validTarget(const Rule &rule, const Settings &settings) const;
    static int targetAddress(const Rule &rule, const Settings &settings);
    // 故障事件限流：首次故障立即上报，之后同一规则按间隔上报。
    bool shouldEmitFault(RuleState &state);
    // 更新故障文案；文案变化时重新武装上报时间，避免“换成另一种故障”
    // 被上一条故障的 60 秒限流吞掉。
    void raiseFault(RuleState &state, const QString &fault);

    QHash<int, RuleState> m_states;
    QHash<int, int> m_owners;
    Settings m_settingsCache;
    qint64 m_nowMs = 0;
};

} // namespace monitor

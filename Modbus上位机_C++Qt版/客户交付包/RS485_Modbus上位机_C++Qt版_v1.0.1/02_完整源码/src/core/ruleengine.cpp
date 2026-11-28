#include "core/ruleengine.h"

#include <algorithm>

namespace monitor {

namespace {

// 条件持续成立且处于故障态时的触发重试间隔：每隔该时间重试一次
// dispatch，而不是永久跳过。冲突方已释放时不受该间隔限制，立即自愈。
constexpr qint64 kDispatchRetryIntervalMs = 5000;

// 同一规则故障事件的最小上报间隔：故障态下每 5 秒重试，若每次都写事件，
// 一条永远失败的规则每天会产生约 1.7 万条事件记录。
constexpr qint64 kFaultEventIntervalMs = 60000;

} // namespace

bool RuleEngine::shouldEmitFault(RuleState &state)
{
    if (state.lastFaultEventMs >= 0
        && m_nowMs - state.lastFaultEventMs < kFaultEventIntervalMs) {
        return false;
    }
    state.lastFaultEventMs = m_nowMs;
    return true;
}

void RuleEngine::raiseFault(RuleState &state, const QString &fault)
{
    if (state.fault != fault) {
        state.fault = fault;
        // 故障类型变了（例如冲突变成写入未确认）：立即重新上报，
        // 否则 error 级故障可能被上一条 warning 的限流窗口吞掉。
        state.lastFaultEventMs = -1;
    }
}

void RuleEngine::reset()
{
    m_states.clear();
    m_owners.clear();
}

RuleState &RuleEngine::stateFor(int ruleId)
{
    RuleState &state = m_states[ruleId];
    state.ruleId = ruleId;
    return state;
}

int RuleEngine::targetAddress(const Rule &rule, const Settings &settings)
{
    const int base = rule.targetType == QStringLiteral("direct")
        ? settings.directOutputAddress
        : settings.commandAddress;
    return base + rule.targetIndex;
}

bool RuleEngine::validTarget(const Rule &rule, const Settings &settings) const
{
    if (rule.targetType == QStringLiteral("direct")) {
        return rule.targetIndex >= 0
            && rule.targetIndex < settings.directOutputCount;
    }
    if (rule.targetType == QStringLiteral("command")) {
        return rule.targetIndex >= 0
            && rule.targetIndex < settings.commandCount;
    }
    return false;
}

QHash<int, RulePublicState> RuleEngine::evaluate(
    const QVector<Rule> &rules,
    const QVector<double> &averages,
    qint64 nowMs,
    const Settings &settings,
    const RuleWriteCallback &writeAction,
    const RuleEventCallback &emitEvent,
    const QVector<bool> &validChannels)
{
    m_settingsCache = settings;
    // 墙钟被回拨（NTP 校时、手工改系统时间）会让 nowMs 变负差值，
    // 重试门控、事件限流以及“持续时间”判断都会永久失效。
    // 检测到时钟倒退就重新武装各规则的时间戳（持续时间按新时钟重新计时）。
    if (nowMs < m_nowMs) {
        for (auto it = m_states.begin(); it != m_states.end(); ++it) {
            it.value().lastAttemptMs = -1;
            it.value().lastFaultEventMs = -1;
            if (it.value().activeSinceMs > nowMs) {
                it.value().activeSinceMs = nowMs;
            }
        }
    }
    m_nowMs = nowMs;
    QSet<int> activeIds;
    for (const Rule &rule : rules) {
        if (rule.enabled) {
            activeIds.insert(rule.id);
        }
    }
    // 先释放并清理已停用/已删除规则的状态。若放在规则循环之后处理，
    // 被移除的规则会在本次 evaluate 中继续占着目标输出，使冲突方只能
    // 等到下一轮才可能自愈。
    for (auto it = m_states.begin(); it != m_states.end();) {
        if (!activeIds.contains(it.key())) {
            releaseOwner(it.value());
            it = m_states.erase(it);
        } else {
            ++it;
        }
    }

    for (const Rule &rule : rules) {
        if (!rule.enabled) {
            continue;
        }
        RuleState &state = stateFor(rule.id);
        // 参数变化导致目标地址改变时，先释放旧地址的占用，再按新目标判定。
        // 否则旧地址会被这条规则永久占用（新规则会一直报“目标已被占用”），
        // 而这条规则又因为 dispatched 已置位而不再派发。
        if (state.targetAddress >= 0
            && state.targetAddress != targetAddress(rule, settings)) {
            releaseOwner(state);
            state.targetAddress = -1;
            state.dispatched = false;
            state.conflictFault = false;
            state.fault.clear();
            state.lastAttemptMs = -1;
            state.lastFaultEventMs = -1;
            state.active = false;
            state.activeSinceMs = -1;
        }
        const int channel = rule.channel - 1;
        if (channel < 0 || channel >= averages.size()) {
            state.conflictFault = false;
            raiseFault(state, QStringLiteral("规则通道超出当前 AD 配置"));
            if (shouldEmitFault(state)) {
                emitEvent(QStringLiteral("warning"), state.fault);
            }
            continue;
        }
        if (!validChannels.isEmpty()
            && (channel >= validChannels.size() || !validChannels.at(channel))) {
            if (!state.dispatched) {
                state.active = false;
                state.activeSinceMs = -1;
            }
            continue;
        }
        if (state.fault == QStringLiteral("规则通道超出当前 AD 配置")
            || state.fault == QStringLiteral("规则目标超出当前输出配置")) {
            state.fault.clear();
            state.conflictFault = false;
        }
        if (!validTarget(rule, settings)) {
            state.conflictFault = false;
            raiseFault(state, QStringLiteral("规则目标超出当前输出配置"));
            if (shouldEmitFault(state)) {
                emitEvent(QStringLiteral("warning"), state.fault);
            }
            continue;
        }
        const double value = averages.at(channel);
        const bool above = rule.direction != QStringLiteral("below");
        const bool condition = above ? value >= rule.threshold
                                     : value <= rule.threshold;
        const bool released = above
            ? value <= rule.threshold - std::max(0.0, rule.hysteresis)
            : value >= rule.threshold + std::max(0.0, rule.hysteresis);

        if (condition) {
            if (!state.active) {
                state.active = true;
                state.activeSinceMs = nowMs;
            }
            if (nowMs - state.activeSinceMs >= rule.durationMs) {
                if (!state.dispatched && state.fault.isEmpty()) {
                    state.lastAttemptMs = nowMs;
                    dispatch(rule, state, writeAction, emitEvent, true);
                } else if (!state.fault.isEmpty()) {
                    // 条件持续成立且处于故障态：不再永久跳过。
                    // 冲突方已经释放时立即自愈；其余故障（例如触发命令
                    // 未确认）按固定间隔重试，避免一次失败后永久锁死。
                    const auto owner =
                        m_owners.constFind(targetAddress(rule, settings));
                    const bool conflictResolved = state.conflictFault
                        && (owner == m_owners.cend()
                            || owner.value() == rule.id);
                    if (conflictResolved || state.lastAttemptMs < 0
                        || nowMs - state.lastAttemptMs
                            >= kDispatchRetryIntervalMs) {
                        state.lastAttemptMs = nowMs;
                        dispatch(rule, state, writeAction, emitEvent, true);
                    }
                }
            }
        } else if (state.active && released) {
            if (rule.autoRelease && state.dispatched) {
                state.lastAttemptMs = nowMs;
                if (!dispatch(rule, state, writeAction, emitEvent, false)) {
                    continue;
                }
            }
            releaseOwner(state);
            state.active = false;
            state.activeSinceMs = -1;
            state.dispatched = false;
            state.fault.clear();
            state.conflictFault = false;
        }
    }

    QHash<int, RulePublicState> result;
    for (auto it = m_states.cbegin(); it != m_states.cend(); ++it) {
        const RuleState &state = it.value();
        RulePublicState publicState;
        publicState.active = state.active;
        publicState.fault = state.fault;
        publicState.lastAction = state.lastAction;
        publicState.label = !state.fault.isEmpty()
            ? QStringLiteral("故障")
            : state.dispatched
                ? QStringLiteral("已触发")
                : state.active
                    ? QStringLiteral("计时中")
                    : QStringLiteral("等待");
        result.insert(it.key(), publicState);
    }
    return result;
}

QHash<int, bool> RuleEngine::ownedOutputs() const
{
    QHash<int, bool> result;
    for (auto it = m_states.cbegin(); it != m_states.cend(); ++it) {
        const RuleState &state = it.value();
        if (state.targetAddress < 0) {
            continue;
        }
        const auto owner = m_owners.constFind(state.targetAddress);
        if (owner != m_owners.cend() && owner.value() == state.ruleId) {
            result.insert(state.targetAddress, state.releaseState);
        }
    }
    return result;
}

void RuleEngine::noteManualWrite(int address)
{
    const auto owner = m_owners.constFind(address);
    if (owner == m_owners.cend()) {
        return;
    }
    // 用 find 而不是 operator[]：规则可能已被删除，operator[] 会插进一个
    // ruleId=0 的幽灵状态。
    const auto state = m_states.find(owner.value());
    if (state == m_states.end()) {
        return;
    }
    state.value().dispatched = false;
    state.value().lastAction = QStringLiteral("人工覆盖");
}

bool RuleEngine::dispatch(const Rule &rule,
                          RuleState &state,
                          const RuleWriteCallback &writeAction,
                          const RuleEventCallback &emitEvent,
                          bool trigger)
{
    const int address = targetAddress(rule, m_settingsCache);
    state.targetAddress = address;
    state.releaseState = !rule.triggerState;
    const bool targetState = trigger ? rule.triggerState : !rule.triggerState;
    const auto owner = m_owners.constFind(address);
    if (owner != m_owners.cend() && owner.value() != rule.id) {
        raiseFault(state, QStringLiteral("目标 %1:%2 已被规则 %3 占用")
                              .arg(rule.targetType)
                              .arg(rule.targetIndex + 1)
                              .arg(owner.value()));
        state.conflictFault = true;
        state.dispatched = true;
        if (shouldEmitFault(state)) {
            emitEvent(QStringLiteral("warning"), state.fault);
        }
        return false;
    }

    m_owners.insert(address, rule.id);
    if (writeAction(address, targetState, rule.id)) {
        // 成功即代表故障已解除：必须清除故障文案，否则界面会一直显示“故障”。
        state.fault.clear();
        state.conflictFault = false;
        state.lastFaultEventMs = -1;
        state.lastAction = targetState ? QStringLiteral("ON") : QStringLiteral("OFF");
        if (trigger) {
            state.dispatched = true;
        }
        emitEvent(QStringLiteral("info"),
                  QStringLiteral("规则“%1”%2：写入 %3:%4 %5")
                      .arg(rule.name,
                           trigger ? QStringLiteral("触发") : QStringLiteral("复位"),
                           rule.targetType)
                      .arg(rule.targetIndex + 1)
                      .arg(state.lastAction));
        return true;
    } else {
        state.dispatched = true;
        state.conflictFault = false;
        raiseFault(state, trigger
            ? QStringLiteral("触发命令未确认，规则已锁定，等待条件复位")
            : QStringLiteral("复位命令未确认，输出可能仍保持动作状态"));
        if (shouldEmitFault(state)) {
            emitEvent(QStringLiteral("error"),
                      QStringLiteral("规则“%1”：%2").arg(rule.name, state.fault));
        }
        return false;
    }
}

void RuleEngine::releaseOwner(RuleState &state)
{
    if (state.targetAddress < 0) {
        return;
    }
    const auto owner = m_owners.constFind(state.targetAddress);
    if (owner != m_owners.cend() && owner.value() == state.ruleId) {
        m_owners.remove(state.targetAddress);
    }
}

} // namespace monitor

/** @file sequence.c
 * @brief 对四个按钮输入做脉冲确认，并按共同时刻调度输出。
 */
#include "board.h"
#include "sequence.h"

#define INPUT_CONFIRM_TICKS 77UL /* 3840 Hz 下约 20.05 ms，按下和释放均需稳定达到此时间。 */
#define LIFT_DELAY_TICKS 384UL /* 触发后 100 ms。 */
#define COVER_DELAY_TICKS 3840UL /* 触发后 1000 ms。 */
#define THIRD_DELAY_TICKS 5760UL /* 触发后 1500 ms。 */
#define THIRD_HOLD_TICKS 385UL /* 100 ms 加一拍，补偿时间戳量化。 */
#define RESET_STEP_TICKS 577UL /* 每个 150 ms 间隔加一拍，补偿时间戳量化。 */
#define OUT_LIFT BOARD_OUT(4U) /* 逻辑 OUT4 / PCB 丝印 OUT5：升降。 */
#define OUT_COVER BOARD_OUT(5U) /* 逻辑 OUT5 / PCB 丝印 OUT6：罩合拢。 */
#define OUT_SUCTION BOARD_OUT(7U) /* 逻辑 OUT7 / PCB 丝印 OUT8：吸气。 */
#define NO_OUTPUTS 0U /* 位图为零时全部端子关闭。 */

typedef enum
{
    SEQ_IDLE, /* 空闲，仅接受新确认的单路脉冲。 */
    SEQ_WAIT_LIFT, /* 等待开启 OUT4。 */
    SEQ_WAIT_COVER, /* 等待开启 OUT5。 */
    SEQ_WAIT_THIRD, /* 等待开启按钮对应的专用输出。 */
    SEQ_HOLD_THIRD, /* 专用输出有效，等待切换为 OUT7。 */
    SEQ_HOLD_SUCTION, /* OUT7 有效，等待关闭。 */
    SEQ_WAIT_COVER_OFF, /* OUT7 已关闭，等待关闭 OUT5。 */
    SEQ_WAIT_LIFT_OFF /* OUT5 已关闭，等待关闭 OUT4。 */
} SequencePhase;

typedef struct
{
    bool raw_active; /* 当前候选电平；true 表示 MCU 侧为低。 */
    bool stable_active; /* 已确认有效或已锁定；启动和忙时按下均须先确认释放。 */
    uint32_t changed_at; /* 候选电平开始时的节拍，用于确认其持续时间。 */
} InputState;

typedef struct
{
    InputState inputs[BOARD_INPUT_COUNT]; /* 四路各自确认电平，避免相互影响。 */
    SequencePhase phase; /* 动作当前阶段，决定下一次输出变化。 */
    uint32_t started_at; /* 本次脉冲确认的节拍，前三次开启共用。 */
    uint32_t switched_at; /* 最近一次提交输出后的节拍，用于保持和复位。 */
    uint16_t third; /* 当前按钮对应的专用输出位，空闲时清零。 */
} SequenceState;

static SequenceState g_sequence; /* 主循环独占的输入和动作状态，不在 ISR 中修改。 */

/** @brief 逐路确认输入翻转，并提取本轮新出现的有效边沿。
 * @param raw 低有效已转换为置位的四路原始位图。
 * @param now 当前硬件节拍，用于判断候选持续时间。
 * @param busy true 表示动作未完成，本轮检测到的按下不得触发。
 * @return 新确认的触发位图，零表示无新事件。
 */
static uint8_t confirm_inputs(uint8_t raw, uint32_t now, bool busy)
{
    uint8_t index; /* 逐路扫描四个输入状态，始终在数组范围内。 */
    uint8_t events = 0U; /* 从无新边沿开始，只累计本轮有效翻转。 */
    uint8_t mask = 1U; /* 从按钮1所在最低位开始。 */
    bool active; /* 当前通道是否处于 MCU 低电平。 */
    InputState *input; /* 指向本轮通道的独立消抖状态。 */

    for (index = 0U; index < BOARD_INPUT_COUNT; ++index) /* 每轮最多确认四个通道。 */
    {
        input = &g_sequence.inputs[index]; /* 用相同索引关联端口位与输入状态。 */
        active = ((raw & mask) != 0U); /* 把硬件位转换为布尔有效状态。 */
        if (active != input->raw_active) /* 候选刚变化，重新计时。 */
        {
            input->raw_active = active; /* 记录待确认的电平。 */
            input->changed_at = now; /* 从首次观察到变化开始计时。 */
        }
        if (busy && active) /* 忙时看到按下即锁定，不等按下通过消抖。 */
        {
            input->stable_active = true; /* 结束后仍按住也不触发，必须先稳定释放。 */
        }
        else if ((active != input->stable_active) &&
                 ((uint32_t)(now - input->changed_at) >= INPUT_CONFIRM_TICKS)) /* 候选保持足够节拍才接受。 */
        {
            input->stable_active = active; /* 接受新电平，持续按下不会重复触发。 */
            if (active) /* 只上报转为有效的边沿；释放仅恢复触发资格。 */
            {
                events |= mask; /* 保留本轮所有新边沿，用于检测同时触发。 */
            }
        }
        mask <<= 1U; /* 下一通道使用下一个输入位。 */
    }
    return events; /* 只返回空闲时确认的新按下，不保存待执行命令。 */
}

/** @brief 根据唯一有效触发选择第三路输出。
 * @param events 本轮新确认的有效边沿位图。
 * @return 所选输出位；无事件或同轮多路触发时返回零。
 */
static uint16_t select_third(uint8_t events)
{
    switch (events) /* 只接受单路事件，避免未定义的同时触发优先级。 */
    {
        case 0x01U: return BOARD_OUT(6U); /* 按钮1 / Input4：逻辑 OUT6 / PCB 丝印 OUT7（喷漆）。 */
        case 0x02U: return BOARD_OUT(8U); /* 按钮2 / Input5：逻辑 OUT8 / PCB 丝印 OUT9。 */
        case 0x04U: return BOARD_OUT(9U); /* 按钮3 / Input6：逻辑 OUT9 / PCB 丝印 OUT10。 */
        case 0x08U: return BOARD_OUT(10U); /* 按钮4 / Input7：逻辑 OUT10 / PCB 丝印 OUT11。 */
        default: return NO_OUTPUTS; /* 无唯一触发，保持空闲。 */
    }
}

/** @brief 提交下一阶段位图，保存实际提交后的时间作为后续保持起点。
 * @param enabled 本阶段保持开启的输出位图。
 * @param next 提交完成后的阶段。
 */
static void switch_outputs(uint16_t enabled, SequencePhase next)
{
    Board_WriteSequenceOutputs(enabled); /* 只更新实体按钮专属的 OUT4～OUT11。 */
    g_sequence.switched_at = Board_Now(); /* 从 GPIO 写完后计保持时间。 */
    g_sequence.phase = next; /* 本轮只提交一次，后续轮询检查下一阶段。 */
}

/** @brief 建立全关的空闲状态，禁止上电已有效的输入启动动作。 */
void Sequence_Init(void)
{
    uint8_t index; /* 初始化四路独立输入状态。 */
    uint32_t now = Board_Now(); /* 保存上电后开始确认电平的时刻。 */

    for (index = 0U; index < BOARD_INPUT_COUNT; ++index) /* 为四个输入逐一设置启动锁定。 */
    {
        g_sequence.inputs[index].raw_active = true; /* 首次观察到释放时重新记时。 */
        g_sequence.inputs[index].stable_active = true; /* 必须验证释放后才可确认新的有效沿。 */
        g_sequence.inputs[index].changed_at = now; /* 初始化候选起点，避免使用旧时间戳。 */
    }
    g_sequence.started_at = now; /* 空闲时没有实际动作，接收脉冲后重写。 */
    g_sequence.third = NO_OUTPUTS; /* 初次启动没有选中的第三路。 */
    switch_outputs(NO_OUTPUTS, SEQ_IDLE); /* 启动扫描前再次确保全部输出关闭。 */
}

/** @brief 在同一轮中确认输入并处理当前到期阶段。
 * @return 1～4 表示新触发按钮，0 表示没有新触发。
 */
uint8_t Sequence_Poll(void)
{
    uint8_t raw = Board_ReadActiveInputs(); /* 读取四路光耦有效位图。 */
    uint32_t now = Board_Now(); /* 为本轮输入和动作判断建立同一个时间快照。 */
    bool busy = (g_sequence.phase != SEQ_IDLE); /* 最后一拍关闭 OUT4 之前，本轮仍算忙。 */
    uint8_t events = confirm_inputs(raw, now, busy); /* 忙时锁定按下，释放则照常确认。 */
    uint8_t button = 0U; /* 默认无新触发；非零时交给应用层串口上报一次。 */
    uint32_t elapsed; /* 保存当前阶段的已过节拍，按无符号算术跨回绕。 */

    switch (g_sequence.phase) /* 忙时阶段不使用新事件，新触发不会排队。 */
    {
        case SEQ_IDLE:
            g_sequence.third = select_third(events); /* 无唯一事件就保持全关。 */
            if (g_sequence.third != NO_OUTPUTS) /* 确认新的单路触发后才建立共同起点。 */
            {
                if (events == 0x01U) /* 第一个监控位对应按钮1。 */
                {
                    button = 1U; /* 按钮1确认后只报告一次。 */
                }
                else if (events == 0x02U) /* 第二个监控位对应按钮2。 */
                {
                    button = 2U; /* 按钮2确认后只报告一次。 */
                }
                else if (events == 0x04U) /* 第三个监控位对应按钮3。 */
                {
                    button = 3U; /* 按钮3确认后只报告一次。 */
                }
                else if (events == 0x08U) /* 第四个监控位对应按钮4。 */
                {
                    button = 4U; /* 按钮4确认后只报告一次。 */
                }
                g_sequence.started_at = now; /* 三条开启延时从同一时刻独立计算。 */
                g_sequence.phase = SEQ_WAIT_LIFT; /* 第一阶段先等待 OUT4 的 100 ms。 */
            }
            break; /* 空闲轮询不立即打开任何输出。 */
        case SEQ_WAIT_LIFT:
            elapsed = (uint32_t)(now - g_sequence.started_at); /* 获取距确认脉冲的时间。 */
            if (elapsed >= LIFT_DELAY_TICKS) /* 到 100 ms 开启 OUT4。 */
            {
                switch_outputs(OUT_LIFT, SEQ_WAIT_COVER); /* OUT4 保持至最后复位。 */
            }
            break; /* 保持其余输出关闭直到下一阶段。 */
        case SEQ_WAIT_COVER:
            elapsed = (uint32_t)(now - g_sequence.started_at); /* 不与前一输出延时相加。 */
            if (elapsed >= COVER_DELAY_TICKS) /* 从触发到 1000 ms 开启 OUT5。 */
            {
                switch_outputs(OUT_LIFT | OUT_COVER, SEQ_WAIT_THIRD); /* OUT4 不关闭。 */
            }
            break; /* 等待第三路的绝对开启时刻。 */
        case SEQ_WAIT_THIRD:
            elapsed = (uint32_t)(now - g_sequence.started_at); /* 仍从同一确认点起算。 */
            if (elapsed >= THIRD_DELAY_TICKS) /* 从触发到 1500 ms 开启按钮对应的专用输出。 */
            {
                switch_outputs(OUT_LIFT | OUT_COVER | g_sequence.third, SEQ_HOLD_THIRD); /* 开始计算专用输出保持时间。 */
            }
            break; /* 下一轮才判断第三路保持是否完成。 */
        case SEQ_HOLD_THIRD:
            elapsed = (uint32_t)(now - g_sequence.switched_at); /* 从第三路实际提交时刻起算。 */
            if (elapsed >= THIRD_HOLD_TICKS) /* 按钮专用输出完成约 100 ms 的有效保持。 */
            {
                switch_outputs(OUT_LIFT | OUT_COVER | OUT_SUCTION, SEQ_HOLD_SUCTION); /* 同一阶段关闭专用输出并开启 OUT7。 */
            }
            break; /* 不把前一阶段的延后从 OUT7 保持时间里扣除。 */
        case SEQ_HOLD_SUCTION:
            elapsed = (uint32_t)(now - g_sequence.switched_at); /* 从 OUT7 实际开启后计时。 */
            if (elapsed >= RESET_STEP_TICKS) /* OUT7 独立保持约 150 ms。 */
            {
                switch_outputs(OUT_LIFT | OUT_COVER, SEQ_WAIT_COVER_OFF); /* 先关闭 OUT7。 */
            }
            break; /* OUT4 和 OUT5 继续保持。 */
        case SEQ_WAIT_COVER_OFF:
            elapsed = (uint32_t)(now - g_sequence.switched_at); /* 从 OUT7 关闭后起算。 */
            if (elapsed >= RESET_STEP_TICKS) /* 等约 150 ms 后才关闭 OUT5。 */
            {
                switch_outputs(OUT_LIFT, SEQ_WAIT_LIFT_OFF); /* 只保留 OUT4。 */
            }
            break; /* 留出最后一个复位间隔。 */
        case SEQ_WAIT_LIFT_OFF:
            elapsed = (uint32_t)(now - g_sequence.switched_at); /* 从 OUT5 关闭后起算。 */
            if (elapsed >= RESET_STEP_TICKS) /* 最后再等约 150 ms 后关闭 OUT4。 */
            {
                switch_outputs(NO_OUTPUTS, SEQ_IDLE); /* 全关后才允许下一次独立触发。 */
                g_sequence.third = NO_OUTPUTS; /* 清理本次的第三路选择。 */
            }
            break; /* 本轮忙时触发仍丢弃，即使本轮动作刚结束。 */
        default:
            Sequence_Init(); /* 阶段值异常时强制全关，重新要求确认释放。 */
            break; /* 不继续使用损坏的运行阶段。 */
    }
    return button; /* 仅将空闲态接受的新触发交给应用层，不报告忙时按键。 */
}

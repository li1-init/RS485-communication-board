/**
 * @file input_test_main.c
 * @brief 定时扫描和消抖 12 路输入，将电平快照交给串口报告模块。
 */
#include "test_board.h"
#include "test_report.h"

#define SAMPLE_TICKS 38U                                  /* 约 10 ms 的采样间隔。 */
#define STABLE_SAMPLES 3U                                 /* 连续三次不同才确认变化。 */
#define REPORT_TICKS (BOARD_TICKS_PER_SECOND * 3U)          /* 3 秒无变化时主动上报。 */

typedef struct
{
    uint16_t stable;                        /* 已消抖位图，位 0～11 对应实物输入。 */
    uint16_t raw;                           /* 最近一次 GPIO 采样的位图。 */
    uint16_t last_sample;                   /* 最近一次采样起点，单位为 Timer0 节拍。 */
    uint16_t last_report;                   /* 最近一次发送尝试结束的 Timer0 节拍，用于 3 秒上报。 */
    uint8_t consecutive[BOARD_INPUT_COUNT]; /* 每路独立的连续变化次数，到 3 次后归零。 */
} InputTestState;

static InputTestState input_state;         /* 主循环私有状态，启动时各路消抖计数为零。 */

/**
 * @brief 读取原始输入一次，并分别确认各通道的稳定变化。
 */
static void sample_inputs(void)
{
    uint8_t index;                          /* 遍历所有 12 路输入的索引。 */
    uint16_t mask = 1U;                     /* 从 IN1 对应的最低位开始。 */

    input_state.raw = Board_ReadInputs();   /* 同一份 GPIO 快照用于诊断和消抖。 */
    for (index = 0U; index < BOARD_INPUT_COUNT; ++index) /* 每路独立累计，避免相互影响。 */
    {
        if (!((input_state.raw ^ input_state.stable) & mask)) /* 异或后只检查当前位：电平回到稳定值，不确认变化。 */
        {
            input_state.consecutive[index] = 0U; /* 清除尚未达到确认门槛的计数。 */
        }
        else
        {
            ++input_state.consecutive[index];   /* 本路再次读到不同电平，累计一次候选变化。 */
            if (input_state.consecutive[index] >= STABLE_SAMPLES) /* 连续三次不同，确认变化。 */
            {
                input_state.consecutive[index] = 0U; /* 下一次变化重新累计。 */
                input_state.stable ^= mask;     /* 仅翻转已通过消抖的输入位。 */
            }
        }
        mask <<= 1;                            /* 移到下一路输入位。 */
    }
}

/**
 * @brief 持续扫描输入，在状态变化或 3 秒间隔到达时发送诊断报告。
 */
#pragma OPTIMIZE (5)
void main(void)
{
    uint16_t now;                           /* 本轮轮询的 Timer0 节拍。 */
    uint16_t previous;                      /* 采样前的稳定位图，用于识别边沿。 */

    if (!Board_Init())                       /* 配置失败时保持全部输出关闭。 */
    {
        while (true)                         /* 等待复位，避免启动配置不完整的外设。 */
        {
        }
    }
    input_state.raw = BOARD_INPUT_MASK;      /* 光耦默认未导通，初值为全部高电平。 */
    input_state.stable = BOARD_INPUT_MASK;   /* 上电已接通的输入由首次消抖识别。 */
    input_state.last_sample = Board_Now();   /* 后续采样以当前时基为起点。 */
    input_state.last_report = input_state.last_sample; /* 从上电起开始计算首个报告周期。 */
    while (true)                            /* 每轮先采样，再检查是否需要串口上报。 */
    {
        now = Board_Now();                   /* 读取同一轮的原子时间快照。 */
        previous = input_state.stable;       /* 保存采样前的稳定状态。 */
        if ((uint16_t)(now - input_state.last_sample) >= SAMPLE_TICKS) /* 回绕安全的采样间隔。 */
        {
            input_state.last_sample = now;   /* 本轮开始一个新的采样间隔。 */
            sample_inputs();                /* 执行一次原始读取和逐路消抖。 */
        }
        if ((previous != input_state.stable) ||
            ((uint16_t)(now - input_state.last_report) >= REPORT_TICKS)) /* 边沿或心跳触发整组报告。 */
        {
            Report_Input(input_state.stable, input_state.raw); /* 报告模块遇超时自行截断，当次扫描无需等待重发。 */
            input_state.last_report = Board_Now();             /* 从发送结束起重新计算 3 秒。 */
        }
    }
}

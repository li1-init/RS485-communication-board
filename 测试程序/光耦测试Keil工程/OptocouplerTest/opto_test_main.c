/**
 * @file opto_test_main.c
 * @brief 依次测试 12 路物理输出，三轮结束后保持全关。
 */
#include "test_board.h"
#include "test_report.h"

#define OUTPUT_COUNT 12U                                 /* 实板输出端子数。 */
#define TEST_CYCLES 3U                                    /* 跑完三轮后停止切换。 */
#define PHASE_TICKS (BOARD_TICKS_PER_SECOND * 2U)         /* 全关与单路导通阶段各持续 2 秒。 */
#define HEARTBEAT_TICKS BOARD_TICKS_PER_SECOND            /* 测试结束后每秒提示一次。 */

typedef enum
{
    PHASE_ALL_OFF,                                       /* 等待继电器释放及下一路启动。 */
    PHASE_SINGLE_ON,                                     /* 当前一路已导通。 */
    PHASE_DONE                                           /* 三轮结束，保持全关。 */
} OutputPhase;

typedef struct
{
    OutputPhase phase;                                   /* 区分全关等待、单路导通和完成后的心跳阶段。 */
    uint8_t channel;                                     /* 实物端子编号 1～12，换轮时回到 1。 */
    uint8_t cycle;                                       /* 当前测试轮次 1～3，第 3 轮结束后停止切换。 */
    uint16_t phase_started;                              /* 当前阶段起点或上次心跳的 Timer0 节拍。 */
} OutputTestState;

static OutputTestState output_state;                     /* 仅在主循环中更新的测试进度。 */

/**
 * @brief 保持全关，并开始下一路的两秒等待。
 */
static void begin_off_phase(void)
{
    Board_SelectOutput(0U);                              /* 两组输出全部关闭。 */
    /* 按顺序发送下一个端子提示。任一字段超时则结束提示，继续全关计时。 */
    (void)(Report_Text("\r\n  All outputs OFF. Next: OUT") &&
           Report_Channel(output_state.channel) &&
           Report_Text(" in 2 seconds\r\n"));
    output_state.phase = PHASE_ALL_OFF;                  /* 下次到时只开启指定一路。 */
    output_state.phase_started = Board_Now();            /* 全关间隔以提示发送结束为起点。 */
}

/**
 * @brief 关闭当前输出并准备下一通道或结束测试。
 */
static void finish_channel(void)
{
    Board_SelectOutput(0U);                              /* 先关断负载，再发送串口文字。 */
    /* 报告刚关断的端子。任一字段超时则结束提示，继续推进测试。 */
    (void)(Report_Text("  OUT") &&
           Report_Channel(output_state.channel) &&
           Report_Text(" turned OFF. All outputs OFF\r\n"));
    if (output_state.channel == OUTPUT_COUNT)           /* 最后一个端子结束时切换轮次。 */
    {
        if (output_state.cycle == TEST_CYCLES)          /* 三轮完成后不再启动下一路。 */
        {
            output_state.phase = PHASE_DONE;             /* 进入保持全关的空闲阶段。 */
            (void)Report_Text("  ALL TESTS COMPLETED\r\n"); /* 完成提示超时也进入全关心跳阶段。 */
            output_state.phase_started = Board_Now();    /* 从完成提示后开始心跳计时。 */
            return;                                      /* 结束当前通道处理。 */
        }
        ++output_state.cycle;                            /* 下一轮从 OUT1 重新开始。 */
        output_state.channel = 1U;                       /* 复位端子编号。 */
    }
    else                                                /* 当前不是末路，继续同一轮。 */
    {
        ++output_state.channel;                          /* 本轮还有端子，顺延一路。 */
    }
    begin_off_phase();                                  /* 进入下一路前的全关间隔。 */
}

/**
 * @brief 按非阻塞时基运行单路顺序测试。
 */
#pragma OPTIMIZE (5)
void main(void)
{
    uint16_t now;                                        /* 当前 Timer0 时间戳，用于阶段判断。 */

    if (!Board_Init())                                   /* 初始化异常时保持安全输出状态。 */
    {
        while (true)                                     /* 等待复位，不启动输出测试。 */
        {
        }
    }
    output_state.channel = 1U;                           /* 第一轮从实板 OUT1 开始。 */
    output_state.cycle = 1U;                             /* 轮次从一开始计数。 */
    (void)Report_Text("RS485 Optocoupler Output Test - 9600 8N1\r\n"); /* 尝试报告固件标识，超时仍开始测试。 */
    begin_off_phase();                                   /* 开启首路前先保持全关。 */
    while (true)                                         /* 按阶段定时推进，不用软件延时。 */
    {
        now = Board_Now();                               /* 读取原子时间戳。 */
        if (output_state.phase == PHASE_DONE)           /* 完成后只周期性发送心跳。 */
        {
            if ((uint16_t)(now - output_state.phase_started) >= HEARTBEAT_TICKS) /* 满一秒提示一次。 */
            {
                (void)Board_SendChar('.');                /* 心跳超时也等待下一周期，避免连续重发。 */
                output_state.phase_started = now;        /* 更新下一次心跳的计时起点。 */
            }
        }
        else if ((uint16_t)(now - output_state.phase_started) >= PHASE_TICKS) /* 当前阶段已满两秒。 */
        {
            if (output_state.phase == PHASE_ALL_OFF)    /* 全关等待已结束，只打开指定端子。 */
            {
                Board_SelectOutput(output_state.channel); /* 按实板映射开启当前一路。 */
                output_state.phase = PHASE_SINGLE_ON;      /* 下一阶段结束时关断输出。 */
                output_state.phase_started = Board_Now(); /* 从实际导通后开始计时。 */
            }
            else                                         /* 单路保持时间已到，先关断再推进。 */
            {
                finish_channel();                        /* 关断本路并推进顺序。 */
            }
        }
    }
}

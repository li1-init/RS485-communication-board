/** @file board.c
 * @brief 驱动 STC12C5A60S2 的光耦接口与 Timer0 硬件时基。
 */
#include "board.h"
#include "STC12C5A60S2.H"

#define PORT_RELEASED 0xFFU /* 低有效输出关闭；输入锁存置高。 */
#define P2_OUTPUT_MASK 0x3CU /* P2.2～P2.5 为 OUT11～OUT8。 */
#define P2_INPUT_MASK 0xC3U  /* P2.0、P2.1、P2.6、P2.7 为输入。 */
#define P3_INPUT_MASK 0xBCU  /* P3.2～P3.5、P3.7 为输入。 */
#define P4_INPUT_MASK 0x13U  /* P4.0、P4.1、P4.4 为输入。 */
#define TIMER0_1T_MASK 0x80U /* AUXR.7 清零后 Timer0 使用 12T。 */
#define TIMER0_MODE_MASK 0x0FU /* TMOD 低半字节属于 Timer0。 */
#define TIMER0_AUTO_RELOAD 0x02U /* 内部时钟、8 位自动重装，不受外部门控。 */
#define TIMER0_RELOAD 16U /* 11.0592 MHz / 12 / (256 - 16) = 3840 Hz。 */
#define TIMER0_SELF_TEST_POLLS 2048U /* 自检轮询上限，停表时保持全关。 */
#define BOARD_OUT_COUNT 12U /* 物理输出总数。 */
#define PORT0_OUT_COUNT 8U /* OUT0～OUT7 位于 P0，其余位于 P2。 */

static volatile uint32_t g_ticks; /* ISR 异步更新的 32 位节拍，volatile 禁止缓存快照。 */

/** @brief 设置安全 GPIO 电平，并验证 Timer0 能推进后开放时基中断。
 * @return true 表示自检通过，false 表示停表且输出保持关闭。
 */
bool Board_Init(void)
{
    uint16_t guard; /* 自检轮询索引，达到上限退出。 */

    EA = false; /* GPIO 和计数准备好前禁止中断。 */
    P0 = PORT_RELEASED; /* 切换推挽之前先将八路输出关断。 */
    P2 = PORT_RELEASED; /* 同时关断另外四路，输入锁存保持高。 */
    P3 |= P3_INPUT_MASK; /* 释放输入锁存，保留闲置外设脚。 */
    P4 |= P4_INPUT_MASK; /* 释放输入锁存，由外部上拉定义空闲电平。 */
    P0M1 = 0U; /* P0 推挽模式的 M1 全清。 */
    P0M0 = PORT_RELEASED; /* P0 全部为推挽输出，主动维持关闭电平。 */
    P2M0 = P2_OUTPUT_MASK; /* 仅输出位设 M0，避免向外部输入驱动电流。 */
    P2M1 = P2_INPUT_MASK; /* 其余四位配置高阻输入。 */
    P3M0 &= (uint8_t)~P3_INPUT_MASK; /* 对输入清 M0，保留其余位。 */
    P3M1 |= P3_INPUT_MASK; /* 对输入置 M1，选择高阻。 */
    P4M0 &= (uint8_t)~P4_INPUT_MASK; /* 对输入清 M0，保留其余位。 */
    P4M1 |= P4_INPUT_MASK; /* 对输入置 M1，选择高阻。 */
    TR0 = false; /* 暂停计数再配置自动重装。 */
    AUXR &= (uint8_t)~TIMER0_1T_MASK; /* 选用测试基线验证过的 12T 分频。 */
    TMOD = (TMOD & (uint8_t)~TIMER0_MODE_MASK) | TIMER0_AUTO_RELOAD; /* 不改 Timer1 配置。 */
    TH0 = TIMER0_RELOAD; /* 持续运行时由硬件重装，避免软件重装造成漂移。 */
    TL0 = TIMER0_RELOAD; /* 首个周期使用相同长度。 */
    TF0 = false; /* 清除旧溢出，自检只接受新溢出。 */
    TR0 = true; /* 启动自检计数。 */
    for (guard = 0U; guard < TIMER0_SELF_TEST_POLLS; ++guard) /* 最多 2048 次，等待首次溢出。 */
    {
        if (TF0) /* 观察到新溢出，证明硬件计数在运行。 */
        {
            TR0 = false; /* 清理自检状态后建立统一的时间零点。 */
            TF0 = false; /* 不把自检周期算入业务节拍。 */
            TL0 = TIMER0_RELOAD; /* 从一个完整的硬件周期开始。 */
            g_ticks = 0UL; /* 启动前无累计节拍。 */
            ET0 = true; /* 仅开放 Timer0 的溢出中断。 */
            EA = true; /* 配置完成后允许处理中断。 */
            TR0 = true; /* 正式启动连续硬件节拍。 */
            return true; /* 应用可开始监视输入。 */
        }
    }
    TR0 = false; /* 未观察到溢出，停止故障时基。 */
    return false; /* 不允许应用进入动作流程。 */
}

/** @brief 在每次 Timer0 自动重装时累计一个节拍。 */
void Timer0_Isr(void) interrupt 1
{
    ++g_ticks; /* 32 位计数自然回绕，不在中断中处理业务。 */
}

/** @brief 暂停 Timer0 中断以原子读取四字节节拍。
 * @return 本次读取的 32 位节拍快照，单位为 1/3840 秒。
 */
uint32_t Board_Now(void)
{
    bool irq_enabled = ET0; /* 保存调用前的 Timer0 中断状态。 */
    uint32_t snapshot; /* 保存一次完整的节拍，用于模块间比较。 */

    ET0 = false; /* 避免 8 位 MCU 逐字节读取时被 ISR 改写。 */
    snapshot = g_ticks; /* 在短临界区内复制四字节。 */
    ET0 = irq_enabled; /* 恢复原状态，不丢弃挂起的溢出标志。 */
    return snapshot; /* 调用者用无符号差值判断定时到期。 */
}

/** @brief 将逻辑 Input4～Input7 的低电平转换成按钮有效位图。
 * @return 位 0～3 分别对应按钮1～按钮4，置位表示输入有效。
 */
uint8_t Board_ReadActiveInputs(void)
{
    uint8_t active_inputs = 0U; /* 从全无效开始累加实际拉低的 GPIO。 */

    active_inputs |= P21 ? 0U : 0x01U; /* Input4 / 按钮1：PCB 丝印 EXT_IN8、U124、P2.1。 */
    active_inputs |= P20 ? 0U : 0x02U; /* Input5 / 按钮2：PCB 丝印 EXT_IN7、U125、P2.0。 */
    active_inputs |= P40 ? 0U : 0x04U; /* Input6 / 按钮3：PCB 丝印 EXT_IN6、U126、P4.0。 */
    active_inputs |= P37 ? 0U : 0x08U; /* Input7 / 按钮4：PCB 丝印 EXT_IN5、U127、P3.7。 */
    return active_inputs; /* 业务层不再直接读取端口寄存器。 */
}

/** @brief 按实板映射更新全部输出，保留 P2 输入锁存电平。
 * @param enabled OUT0～OUT11 的逻辑开启位图，未置位的输出关闭。
 */
void Board_WriteOutputs(uint16_t enabled)
{
    static const uint8_t code pin_masks[BOARD_OUT_COUNT] = /* 数组下标就是零起始 OUT 编号。 */
    {
        0x08U, 0x04U, 0x02U, 0x01U, 0x10U, 0x20U, 0x40U, 0x80U, /* 逻辑 OUT0～7 对应 PCB 丝印 OUT1～8 / P0。 */
        0x20U, 0x10U, 0x08U, 0x04U /* 逻辑 OUT8～11 对应 PCB 丝印 OUT9～12 / P2。 */
    };
    uint8_t index; /* 遍历 12 个已知输出位，不超出映射表。 */
    uint8_t port0 = PORT_RELEASED; /* P0 目标锁存值，默认关闭全部输出。 */
    uint8_t port2 = PORT_RELEASED; /* P2 目标锁存值，输入位始终保持为高。 */

    for (index = 0U; index < BOARD_OUT_COUNT; ++index) /* 逐个位把逻辑开启翻译成低电平。 */
    {
        if ((enabled & 1U) != 0U) /* 低位表示本次要开启对应实物端子。 */
        {
            if (index < PORT0_OUT_COUNT) /* 前八路属于 P0。 */
            {
                port0 &= (uint8_t)~pin_masks[index]; /* 仅拉低选中的 P0 引脚。 */
            }
            else /* 后四路属于 P2。 */
            {
                port2 &= (uint8_t)~pin_masks[index]; /* 仅拉低输出位，不改输入位锁存。 */
            }
        }
        enabled >>= 1U; /* 将下一路移入最低位。 */
    }
    P2 = port2; /* 先提交 P2 上的输出复位，再统一更新 P0。 */
    P0 = port0; /* 同一端口上的第三路与 OUT7 通过同一写入切换。 */
}

/**
 * @file test_board.c
 * @brief 封装 STC12C5A60S2 的光耦引脚、Timer0 节拍和 UART1 发送。
 */
#include "test_board.h"
#include "STC12C5A60S2.H"
#include "test_config.h"

#define P2_OUTPUT_MASK 0x3CU                /* P2.2～P2.5 为逻辑 OUT8～OUT11。 */
#define P2_INPUT_MASK 0xC3U                 /* P2.0、P2.1、P2.6、P2.7 接输入光耦。 */
#define P3_INPUT_MASK 0xBCU                 /* P3.2～P3.5、P3.7 接输入光耦。 */
#define P4_INPUT_MASK 0x13U                 /* P4.0、P4.1、P4.4 接输入光耦。 */
#define TIMER_MODE_AUTO_RELOAD 0x22U        /* Timer0 和 Timer1 均为 8 位自动重装模式。 */
#define TICK_RELOAD 16U                     /* 256−16=240 个 12T 定时器计数产生一个节拍。 */
#define UART_RELOAD 0xFDU                   /* 11.0592 MHz ÷ 12 ÷ (256−253) ÷ 32 = 9600 波特。 */
#define UART_MODE 0x50U                     /* UART1 模式 1，8 位数据、1 位停止位，允许接收。 */
#define UART_TIMEOUT_TICKS 20U              /* 约 5.2 ms，覆盖 9600、8N1 的约 1.04 ms 字符时间。 */
#define UART_POLL_LIMIT 4096U               /* 时基故障时，最多检查 TI 4096 次后仍会退出。 */
#define RELAY_TOGGLE_TICKS (BOARD_TICKS_PER_SECOND * 3UL / 2UL) /* 1.5 秒翻转一次。 */
#define PCA_CLOCK_SYSCLK_DIV12 0x00U          /* CMOD 选择系统时钟 ÷12，同时关闭 PCA 溢出中断。 */
#define PCA_COUNTS_US_NUMERATOR 576UL        /* 921600 Hz 对应每微秒 576/625 个 PCA 计数。 */
#define PCA_COUNTS_US_DENOMINATOR 625UL      /* 标称晶振 11.0592 MHz ÷12 后的微秒换算分母。 */
#define PCA_STARTUP_CHECK_US 10UL            /* 上电等待多个计数，检查 PCA 能否持续运行。 */
#define PCA_READ_ATTEMPTS 3U                 /* 高字节变化时重新读取，连续 3 次失败则返回。 */
#define PCA_STALL_POLLS 1024U               /* 连续 1024 次没有计数变化，判定计数停止。 */

static volatile uint16_t timer_ticks;       /* Timer0 异步递增，由主循环读取，volatile 禁止缓存读值。 */
#if TEST_RELAY_ENABLED
static uint16_t relay_ticks;                /* 中断专用的继电器节拍计数，到 5760 后归零并翻转 OUT1。 */
#endif

sbit RELAY_OUT1 = P0^3;                     /* 逻辑 OUT0（实物丝印 OUT1）低电平导通。 */

/**
 * @brief 装载 UART1 的 9600、8N1 配置，供首次初始化和发送故障恢复使用。
 */
static void configure_uart(void)
{
    TR1 = false;                    /* 停止波特率定时器，避免重装期间产生异常时钟。 */
    TH1 = UART_RELOAD;              /* 设置下一次溢出后的自动重装值。 */
    TL1 = UART_RELOAD;              /* 让首次计数周期也使用相同分频。 */
    SCON = UART_MODE;               /* 配置帧格式并清除上一次收发标志。 */
}

/**
 * @brief 读取持续运行的 16 位 PCA 计数器，避免在低字节进位时拼出错误的时间戳。
 * @param count 接收计数的指针，由板级延时函数传入有效地址。
 * @return true 表示读到一致的高低字节，false 表示有限次重读仍未取得一致值。
 */
static bool read_pca_count(uint16_t *count)
{
    uint8_t attempt;                          /* 最多尝试 PCA_READ_ATTEMPTS 次。 */
    uint8_t high;                             /* 保存读低字节前的高字节，用于检查进位。 */
    uint8_t low;                              /* 保存两个高字节读数之间的低字节。 */

    for (attempt = 0U; attempt < PCA_READ_ATTEMPTS; ++attempt) /* 最多读取三次，进位时重试但不死等。 */
    {
        high = CH;                            /* 记录采样开始时的高字节。 */
        low = CL;                             /* 读取 PCA 计数器的低字节。 */
        if (high == CH)                       /* 高字节一致时可采用刚读到的低字节。 */
        {
            *count = ((uint16_t)high << 8U) | low; /* 将高低字节拼成完整的 16 位计数。 */
            return true;                      /* 调用者可以用此快照计算时间差。 */
        }
    }
    return false;                             /* 快照不可靠，结束此次延时。 */
}

/**
 * @brief 按 PCA 硬件计数等待指定时间，累计相邻读数之差以跨越多次回绕。
 * @param duration_us 延时微秒数，0 立即成功，上限为 BOARD_DELAY_MAX_US。
 * @return true 表示达到目标时间，false 表示参数越界或 PCA 无法提供计时。
 */
bool Board_DelayUs(uint32_t duration_us)
{
    uint32_t remaining;                       /* 尚需等待的 PCA 计数，单位为硬件周期。 */
    uint16_t previous;                        /* 上一次有效采样的 PCA 计数。 */
    uint16_t current;                         /* 本次有效采样的 PCA 计数。 */
    uint16_t elapsed;                         /* 两次采样间隔的计数，按 16 位自然回绕。 */
    uint16_t stalled = 0U;                     /* 连续无计数变化的轮询次数，达到上限即退出。 */

    if (duration_us == 0UL)                  /* 零延时直接成功，适合调用者传入可选等待量。 */
    {
        return true;                          /* 无需访问硬件。 */
    }
    if ((duration_us > BOARD_DELAY_MAX_US) || !CR) /* 拒绝越界时间和未运行的 PCA。 */
    {
        return false;                         /* 无法提供有效延时。 */
    }
    /* 向上取整并补一个计数周期，覆盖开始采样时已走过的不足一拍的相位。 */
    remaining = (duration_us * PCA_COUNTS_US_NUMERATOR + PCA_COUNTS_US_DENOMINATOR - 1UL)
                / PCA_COUNTS_US_DENOMINATOR + 1UL;
    if (!read_pca_count(&previous))            /* 换算完成后读取起点，保证从有效硬件快照开始。 */
    {
        return false;                         /* 未取得有效起点。 */
    }
    while (stalled < PCA_STALL_POLLS)          /* 时间达标即返回，停表或读取失败则提前退出。 */
    {
        if (!read_pca_count(&current))         /* 读数异常时结束，避免采用不一致的时间戳。 */
        {
            return false;                     /* 本次计时无法继续。 */
        }
        elapsed = (uint16_t)(current - previous); /* 模 65536 相减，跨零时仍得到正确的计数增量。 */
        if (elapsed == 0U)                     /* 两次计数相同，继续观察硬件是否停表。 */
        {
            ++stalled;                        /* 累计连续无进展的轮数。 */
            continue;                         /* 本轮没有时间增量，跳过剩余时间的更新。 */
        }
        if ((uint32_t)elapsed >= remaining)    /* 硬件计数已经覆盖剩余等待时间。 */
        {
            return true;                      /* 已完成指定时间的延时。 */
        }
        remaining -= elapsed;                 /* 从目标中扣除已经过去的硬件周期。 */
        previous = current;                   /* 将当前快照用作下一次差值计算的起点。 */
        stalled = 0U;                         /* 计数仍在推进，清除连续停表计数。 */
    }
    return false;                             /* PCA 长时间无变化，放弃本次等待。 */
}

/**
 * @brief 安全关闭输出并配置 GPIO、UART1、Timer0 和 PCA 硬件延时计数器。
 * @return true 表示寄存器校验和 PCA 计时自检通过，false 表示初始化失败。
 */
bool Board_Init(void)
{
    EA = false;                     /* 配置完成前屏蔽中断，避免输出提前翻转。 */
    P0 = 0xFFU;                     /* 先置高逻辑 OUT0～OUT7 锁存值，模式切换时保持关断。 */
    P2 = 0xFFU;                     /* 先关断逻辑 OUT8～OUT11，并释放同端口的输入线。 */
    P3 = 0xFFU;                     /* 释放 P3 输入和串口引脚，使串口 TX 默认空闲为高。 */
    P4 = 0xFFU;                     /* 释放 P4 上的光耦输入线。 */
    P0M1 = 0x00U;                   /* 配合 P0M0 将 P0 全部设为推挽输出。 */
    P0M0 = 0xFFU;                   /* P0 的八路输出主动保持安全高电平。 */
    P2M0 = P2_OUTPUT_MASK;           /* P2 仅输出位选择推挽，输入位的 M0 置零。 */
    P2M1 = P2_INPUT_MASK;            /* P2 输入设为高阻，由实板外部上拉提供高电平。 */
    P3M0 &= (uint8_t)~P3_INPUT_MASK; /* 清除 P3 输入位的 M0，保留 UART1 等其他引脚模式。 */
    P3M1 |= P3_INPUT_MASK;           /* 将 P3 上的光耦输入全部设为高阻。 */
    P4M0 &= (uint8_t)~P4_INPUT_MASK; /* 清除 P4 输入位的 M0，保留其他位。 */
    P4M1 |= P4_INPUT_MASK;           /* 将 P4 上的光耦输入全部设为高阻。 */

    AUXR &= 0x3EU;                   /* 保留位 1～5，清除位 7、6、0，选择 12T 和 Timer1 波特率。 */
    PCON &= 0x7FU;                   /* 清除 SMOD，保持标准波特率分频。 */
    TMOD = TIMER_MODE_AUTO_RELOAD;   /* 定时器使用内部时钟并自动重装。 */
    configure_uart();               /* 装载波特率和帧格式，等待配置回读通过再启动。 */
    TH0 = TICK_RELOAD;              /* 设置 Timer0 后续周期的重装值。 */
    TL0 = TICK_RELOAD;              /* 将首次定时周期和后续周期设为同一长度。 */
    TF0 = false;                   /* 清除旧溢出标志，避免初始化后多累计一次节拍。 */
    if ((TMOD != TIMER_MODE_AUTO_RELOAD) || (TH1 != UART_RELOAD) ||
        ((SCON & 0xF0U) != UART_MODE)) /* 关键配置未生效时，禁止启动通信和继电器周期。 */
    {
        return false;               /* 输出仍处于上电关断状态。 */
    }
    CR = false;                     /* 暂停 PCA 后才能设置时钟和清零计数。 */
    CMOD = PCA_CLOCK_SYSCLK_DIV12;  /* 以 921600 Hz 标称频率计数，关闭溢出中断。 */
    CH = 0U;                        /* 清零上电计数的高字节。 */
    CL = 0U;                        /* 清零上电计数的低字节。 */
    CF = false;                     /* 清除已有的 PCA 溢出标志。 */
    CR = true;                      /* 启动 PCA 自由运行计数，应用延时期间保持开启。 */
    if (!Board_DelayUs(PCA_STARTUP_CHECK_US)) /* 验证 PCA 计数推进后再启动应用时基。 */
    {
        CR = false;                 /* 停止故障计数器，留待复位后重新初始化。 */
        return false;                /* 上级保持全部光耦输出关闭。 */
    }
    TR1 = true;                     /* 启动 UART1 波特率定时器。 */
    ET0 = true;                     /* 允许 Timer0 溢出中断更新系统时基。 */
    TR0 = true;                     /* 启动约 260 µs 的固定节拍。 */
    EA = true;                      /* 所有配置就绪后开放中断，开始继电器计时。 */
    return true;                    /* 板级外设已配置并启动，应用可以开始扫描。 */
}

/**
 * @brief 更新 Timer0 节拍。输入诊断模式下每 1.5 秒额外翻转实物 OUT1。
 */
void Timer0_Isr(void) interrupt 1
{
    ++timer_ticks;                  /* 节拍按 16 位回绕，应用使用无符号差值计算间隔。 */
#if TEST_RELAY_ENABLED
    ++relay_ticks;                  /* 累加本次继电器翻转后经过的节拍。 */
    if (relay_ticks == RELAY_TOGGLE_TICKS) /* 每到 5760 个节拍切换一次吸合或释放。 */
    {
        relay_ticks = 0U;           /* 下一段 1.5 秒从当前边界重新开始。 */
        RELAY_OUT1 = !RELAY_OUT1;   /* 只翻转逻辑 OUT0，其他输出继续关闭。 */
    }
#endif
}

#if !TEST_RELAY_ENABLED
/**
 * @brief 按逻辑 OUT0～OUT11 映射写入独占输出位，切换前先关掉两组输出。
 * @param channel 逻辑输出编号 0～11，超出范围时保持全关。
 */
void Board_SelectOutput(uint8_t channel)
{
    /* 存于程序存储器的 12 路低有效位掩码，按逻辑 OUT0～OUT11 排列。 */
    static const uint8_t code output_bits[] =
    {
        0x08U, 0x04U, 0x02U, 0x01U, 0x10U, 0x20U, 0x40U, 0x80U, /* OUT0～OUT7 对应 P0.3、P0.2、P0.1、P0.0、P0.4～P0.7。 */
        0x20U, 0x10U, 0x08U, 0x04U                              /* OUT8～OUT11 对应 P2.5～P2.2。 */
    };
    uint8_t output_mask;             /* 保存所选端子的低有效位，其他输出位保持高。 */

    P0 = 0xFFU;                      /* 关断第一组输出。 */
    P2 |= P2_OUTPUT_MASK;            /* 关断第二组输出并保留其他位。 */
    if (channel >= sizeof(output_bits)) /* 越界时保持全关并避免数组越界。 */
    {
        return;                      /* 全关状态已写入。 */
    }
    output_mask = output_bits[channel]; /* 逻辑编号和数组索引均从 0 起。 */
    if (channel < 8U)                /* 前八路由 P0 控制。 */
    {
        P0 &= (uint8_t)~output_mask; /* 将选中的 P0 输出位拉低。 */
    }
    else                             /* 后四路由 P2 控制。 */
    {
        P2 &= (uint8_t)~output_mask; /* 将选中的 P2 输出位拉低。 */
    }
}
#endif

/**
 * @brief 短暂屏蔽 Timer0 中断以读取一致的 16 位节拍。
 * @return 自板级时基启动以来累计的 Timer0 节拍，按 16 位自然回绕。
 */
uint16_t Board_Now(void)
{
    const bool timer_interrupt_enabled = ET0; /* 保存调用前的 Timer0 中断状态。 */
    uint16_t ticks;                            /* 保存一次完整的高低字节快照。 */

    ET0 = false;                     /* 禁止 ISR 在两次字节读取之间改写计数。 */
    ticks = timer_ticks;             /* 复制完整 16 位时间戳。 */
    ET0 = timer_interrupt_enabled;   /* 按调用前状态恢复中断，保留原有屏蔽设置。 */
    return ticks;                    /* 返回快照供应用使用无符号时间差。 */
}

#if TEST_RELAY_ENABLED
/**
 * @brief 按实板光耦网络把各 GPIO 电平汇总成端子顺序的位图。
 * @return 位 0～11 依次对应 IN1～IN12，置位为高，清位为低。
 */
uint16_t Board_ReadInputs(void)
{
    uint16_t levels = 0U;            /* 从全低位图开始，只置位实际读到高电平的通道。 */

    levels |= P41 ? 0x001U : 0U;    /* P4.1 接 IN1，读高时置位第 0 位。 */
    levels |= P44 ? 0x002U : 0U;    /* P4.4 接 IN2，读高时置位第 1 位。 */
    levels |= P27 ? 0x004U : 0U;    /* P2.7 接 IN3，读高时置位第 2 位。 */
    levels |= P26 ? 0x008U : 0U;    /* P2.6 接 IN4，读高时置位第 3 位。 */
    levels |= P21 ? 0x010U : 0U;    /* P2.1 接 IN5，读高时置位第 4 位。 */
    levels |= P20 ? 0x020U : 0U;    /* P2.0 接 IN6，读高时置位第 5 位。 */
    levels |= P40 ? 0x040U : 0U;    /* P4.0 接 IN7，读高时置位第 6 位。 */
    levels |= P37 ? 0x080U : 0U;    /* P3.7 接 IN8，读高时置位第 7 位。 */
    levels |= P32 ? 0x100U : 0U;    /* P3.2 接 IN9，读高时置位第 8 位。 */
    levels |= P33 ? 0x200U : 0U;    /* P3.3 接 IN10，读高时置位第 9 位。 */
    levels |= P34 ? 0x400U : 0U;    /* P3.4 接 IN11，读高时置位第 10 位。 */
    levels |= P35 ? 0x800U : 0U;    /* P3.5 接 IN12，读高时置位第 11 位。 */
    return levels;                   /* 返回 MCU 原始电平，外部光耦导通表现为低位。 */
}
#endif

/**
 * @brief 发送单字节，若发送标志未按时出现则恢复 UART。
 * @param character 写入 SBUF 的字符。
 * @return true 表示硬件确认发送，false 表示当前字符超时。
 */
bool Board_SendChar(uint8_t character)
{
    const uint16_t started_at = Board_Now(); /* 起点为写 SBUF 前的 Timer0 节拍。 */
    uint16_t guard;                         /* 最多轮询 4096 次，防止时基停止后无法退出。 */

    SBUF = character;                        /* 写发送寄存器启动当前字符。 */
    for (guard = 0U; guard < UART_POLL_LIMIT; ++guard) /* 等待 TI 或任一超时条件。 */
    {
        if (TI)                             /* 硬件置位 TI 表示当前字符可以结束等待。 */
        {
            TI = false;                     /* 清除本次标志，使下一次等待只认新字符。 */
            return true;                    /* 当前字符发送完成，允许继续组帧。 */
        }
        if ((uint16_t)(Board_Now() - started_at) >= UART_TIMEOUT_TICKS) /* 时基回绕后仍按无符号差值计时。 */
        {
            break;                          /* 已达到单字符等待上限，结束轮询。 */
        }
    }
    configure_uart();                       /* 清理本次失败的收发状态并恢复原来的配置。 */
    TR1 = true;                             /* 恢复波特率时钟，允许下一组状态重试。 */
    return false;                           /* 当前字符超时，上层中止本组发送。 */
}

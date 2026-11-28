#include "adc.h"                        // 引入 ADC 模块对外接口和样本数量定义
#include "board.h"                      // 引入底层 ADC 硬件读取接口
#include "timer.h"                      // 引入系统毫秒计时接口

#define ADC_INTERVAL_MS 200U            // MCU 每约 200 ms 更新一组四路真实原始码。
#define ADC_STARTUP_MS 2U               // ADC 上电后首次转换前的最短稳定等待。

static xdata unsigned int samples[ADC_REGISTER_COUNT]; // 保存最近一轮完整有效的 ADC 样本
static xdata unsigned int pending_samples[ADC_REGISTER_COUNT]; // 暂存当前采集周期，成功后再覆盖旧样本
static unsigned int last_adc;           // 记录上次 ADC 采集启动时间
static unsigned char valid;             // 标记最近一次采集周期是否成功

static void sample_all(void)            // 依次采集四路 ADC 并原子更新样本数组
{
    unsigned char channel, i;           // 声明通道和样本循环计数器
    unsigned int value;                 // 保存单次 ADC 转换值
    valid = 0;                           // 采集开始时先清除有效标志
    for (channel = 0; channel < ADC_CHANNEL_COUNT; ++channel) { // 逐路扫描所有 ADC 通道
        if (board_adc(channel) > 1023) break; // 丢弃切换通道后的首个转换并检查错误
        for (i = 0; i < ADC_SAMPLES_PER_CHANNEL; ++i) { // 为当前通道采集五个正式样本
            value = board_adc(channel); // 读取当前通道的一次 ADC 转换结果
            if (value > 1023) break;    // 超出 10 位范围表示转换无效
            pending_samples[channel * ADC_SAMPLES_PER_CHANNEL + i] = value; // 暂存当前样本
        }                               // 结束当前通道的样本循环
        if (i != ADC_SAMPLES_PER_CHANNEL) break; // 样本数不足时中止本轮完整采集
    }                                   // 结束 ADC 通道扫描
    if (channel != ADC_CHANNEL_COUNT) { // 判断是否有任何通道采集失败
        for (i = 0; i < ADC_REGISTER_COUNT; ++i) samples[i] = ADC_OVERRANGE_CODE; // 将整组样本标记为无效
        return;                         // 失败时不发布部分采集结果
    }                                   // 结束采集失败处理
    for (i = 0; i < ADC_REGISTER_COUNT; ++i) samples[i] = pending_samples[i]; // 一次性发布完整样本组
    valid = 1;                           // 标记本轮四路采集全部有效
}

/**
 * @brief 初始化采样周期，等待 ADC 稳定后执行首轮采集；要求毫秒时基已启动。
 */
void adc_init(void)
{
    unsigned int start_ms = timer_now(); // 记录稳定等待起点，单位为毫秒。
    unsigned int guard = 4096U;         // 时基失效时退出，不无限阻塞。
    unsigned char index;               // 逐个标记 20 个尚不可用的样本。

    while ((unsigned int)(timer_now() - start_ms) < ADC_STARTUP_MS) {
        if (--guard == 0U) {            // 时基未能推进时禁止报告虚假的零伏。
            for (index = 0U; index < ADC_REGISTER_COUNT; ++index) {
                samples[index] = ADC_OVERRANGE_CODE; // 用约定的无效码标记每个样本。
            }
            last_adc = start_ms;       // 时基恢复后由周期任务尝试采样。
            return;                    // 跳过无法确认稳定时间的首轮转换。
        }
    }
    sample_all();                       // 上电后立即填充首组 ADC 样本
    last_adc = timer_now();             // 保存启动时刻以计算下一次采样时间
}

void adc_task(void)                     // ADC 周期任务，由主循环重复调用
{
    unsigned int now = timer_now();     // 获取当前系统毫秒计数
    if ((unsigned int)(now - last_adc) >= ADC_INTERVAL_MS) { // 检查采样周期是否到期
        last_adc = now;                 // 更新采样时间基准
        sample_all();                   // 执行新一轮四通道采样
    }                                   // 未到期时返回主循环继续处理其他任务
}

unsigned int adc_sample(unsigned char index) // 返回指定序号的 ADC 原始样本
{
    if (index >= ADC_REGISTER_COUNT) return ADC_OVERRANGE_CODE; // 越界请求返回无效样本标记
    return samples[index];              // 返回样本数组中对应的 10 位原始值
}

unsigned char adc_is_valid(void)        // 查询最近一次完整采集结果是否有效
{
    return valid;                       // 返回采集有效标志
}


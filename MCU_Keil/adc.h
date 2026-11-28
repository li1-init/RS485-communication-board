#ifndef ADC_H                           // 防止 ADC 头文件被重复包含
#define ADC_H                           // 定义 ADC 头文件保护宏

#define ADC_CHANNEL_COUNT 4             // 定义模拟输入通道数量
#define ADC_SAMPLES_PER_CHANNEL 5       // 定义每个通道每周期保留的样本数
#define ADC_REGISTER_COUNT (ADC_CHANNEL_COUNT * ADC_SAMPLES_PER_CHANNEL) // 计算 ADC 样本寄存器总数
#define ADC_TRIGGER_THRESHOLD 20U       // ADC 原始码触发阈值，暂作为自动规则默认值
#define ADC_CAL_ZERO_CODE 0U            // 每块板零点校准默认值，单位为 ADC 原始码
#define ADC_CAL_FULL_SCALE_CODE 1023U   // 满量程校准默认值，单位为 ADC 原始码
#define ADC_REFERENCE_MV 5000UL         // ADC 参考电压默认值，单位为 mV
#define ADC_DIVIDER_TOP_OHM 4700UL      // ADC 输入串联电阻，单位为 ohm
#define ADC_DIVIDER_BOTTOM_OHM 100000UL // ADC 输入下拉电阻，单位为 ohm
#define ADC_DISPLAY_DECIMALS 3U         // 上位机建议显示的小数位数
#define ADC_OVERRANGE_CODE 0xFFFFU      // ADC 转换失败或超量程时使用的无效码

void adc_init(void);                    // 初始化 ADC 采集模块并执行首轮采样
void adc_task(void);                    // 按设定周期调度一次完整 ADC 采集
unsigned int adc_sample(unsigned char index); // 读取样本数组中指定位置的原始 ADC 值
unsigned char adc_is_valid(void);       // 查询最近一轮 ADC 采集是否完整有效

#endif                                  // 结束 ADC_H 头文件保护

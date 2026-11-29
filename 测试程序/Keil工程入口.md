# 测试程序：Keil 工程入口

后续开发正式程序优先看 [主程序开发参考：测试基线](主程序开发参考-测试基线/README.md)。其中集中收录每项一份 Keil 工程、一份对应 HEX 和问题复盘；下方入口保留原工程位置。

正式程序的输入编号以[数字 I/O 映射](../rs485通讯板技术资料/功能设计说明.md#正式程序数字输入映射)为准。下列输入测试工程与 HEX 保留旧编号。

用 **Keil µVision（安装 C51 工具链）** 打开对应的 `.uvproj`。在左侧 Project 窗口展开 `Application`、`Board` 或 `Serial Report`，双击 `.c` / `.h` 即可查看、修改源码。修改后保存，选择 **Project → Rebuild all target files**，到工程的 `Objects` 目录取新生成的同名 `.hex`。

| 测试 | 可编辑工程 | 应用入口 |
|---|---|---|
| 四路 AD 串口测试 | [FourChannelAdTest.uvproj](四路AD测试Keil工程/FourChannelAdTest.uvproj) | `ad_test_main.c` |
| 光耦输入与 OUT1 继电器测试 | [OptocouplerInputTest.uvproj](光耦测试Keil工程/OptocouplerInputTest/OptocouplerInputTest.uvproj) | `input_test_main.c` |
| 光耦输出逐路测试 | [OptocouplerTest.uvproj](光耦测试Keil工程/OptocouplerTest/OptocouplerTest.uvproj) | `opto_test_main.c` |

三套测试均使用 STC12C5A60S2。`test_board.c/.h` 负责 GPIO、串口和硬件时基，`test_report.c/.h` 负责测试文本；AD 工程的 `test_adc.c/.h` 负责模拟采样。芯片寄存器头文件和启动文件在 `Support`。

自写源码采用中文 Doxygen、就近语句和变量注释。Keil C51 不自带 C99 的定宽整数和布尔标准头，工程通过 `test_types.h` 提供同名类型与 `true` / `false`，无需修改工具链或厂商文件。

`上位机测试程序` 下的 `BurnTestProject` 和 `CommTestProject` 是历史联调工程；它们与以上三套独立诊断固件用途不同。

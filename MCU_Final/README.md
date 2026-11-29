# RS485 通讯板硬件触发联调

双击 `RS485_Final.uvproj`，用 Keil µVision 的 C51 工具链打开。`Application`、`Sequence`、`Board` 分别为入口、动作状态机和硬件驱动。选择 **Project → Rebuild all target files**，烧录文件为 `Objects/RS485_Final.hex`。通过 STC-ISP 选择实际芯片 STC12C5A60S2 烧录；时基按板上 11.0592 MHz 晶振计算。

本阶段使用零起始逻辑通道 `Input0～Input11`、`OUT0～OUT11`。PCB 端子 U 位号及 MCU 引脚按硬件映射表固定，不因逻辑通道编号调整而改变。本工程只把 Input4～Input7 用作四个互斥按钮，不扫描其余输入。板载 CH340K 的 UART1 为 9600、8N1，串口输出 ASCII 按钮行。

## 输入通道

| 逻辑输入 | PCB 丝印 | PCB 端子 | MCU 引脚 | 用途 |
|---|---|---|---|---|
| Input0 | EXT_IN1 | U120 | P2.6 | 其他输入 |
| Input1 | EXT_IN2 | U121 | P2.7 | 其他输入 |
| Input2 | EXT_IN3 | U122 | P4.4 | 其他输入 |
| Input3 | EXT_IN4 | U123 | P4.1 | 其他输入 |
| Input4 | EXT_IN5 | U124 | P3.7 | 按钮1 |
| Input5 | EXT_IN6 | U125 | P4.0 | 按钮2 |
| Input6 | EXT_IN7 | U126 | P2.0 | 按钮3 |
| Input7 | EXT_IN8 | U127 | P2.1 | 按钮4 |
| Input8 | EXT_IN9 | U128 | P3.5 | 其他输入 |
| Input9 | EXT_IN10 | U129 | P3.4 | 其他输入 |
| Input10 | EXT_IN11 | U130 | P3.3 | 其他输入 |
| Input11 | EXT_IN12 | U131 | P3.2 | 其他输入 |

光耦有效时 MCU 读低。按钮1～4分别接 Input4～Input7；按下和释放都需连续稳定约 20 ms，脉冲建议至少 25 ms。上电后各输入须先确认释放。动作期间其他按钮不打断、不排队；按住跨过动作结束不会补触发，须先释放再重新按下。多路在同一轮同时确认时不执行。

## 输出通道

| 逻辑输出 | PCB 丝印 | PCB 端子 | MCU 引脚 | 功能 |
|---|---|---|---|---|
| OUT0 | OUT1 | U192 | P0.3 | 其他功能 |
| OUT1 | OUT2 | U189 | P0.2 | 其他功能 |
| OUT2 | OUT3 | U183 | P0.1 | 其他功能 |
| OUT3 | OUT4 | U180 | P0.0 | 升降 |
| OUT4 | OUT5 | U193 | P0.4 | 罩合拢 |
| OUT5 | OUT6 | U190 | P0.5 | 喷漆 |
| OUT6 | OUT7 | U185 | P0.6 | 吸气 |
| OUT7 | OUT8 | U181 | P0.7 | 其他功能 |
| OUT8 | OUT9 | U194 | P2.5 | 其他功能 |
| OUT9 | OUT10 | U191 | P2.4 | 其他功能 |
| OUT10 | OUT11 | U187 | P2.3 | 其他功能 |
| OUT11 | OUT12 | U182 | P2.2 | 其他功能 |

输出为低有效，逻辑开启时 MCU 引脚拉低；未参与动作的输出保持关闭。程序使用零起始逻辑编号，PCB 丝印保留实物上的一基编号。例如逻辑 OUT3 对应 PCB 丝印 OUT4（升降），逻辑 OUT4 对应 PCB 丝印 OUT5（罩合拢），逻辑 OUT6 对应 PCB 丝印 OUT7（吸气）。PCB 端子和 MCU 引脚按表固定。

## 按钮与动作

| 按钮 | 输入路径 | 专用动作输出 |
|---|---|---|
| 按钮1 | Input4 / U124 / P3.7 | 逻辑 OUT5，PCB 丝印 OUT6（喷漆） |
| 按钮2 | Input5 / U125 / P4.0 | 逻辑 OUT7，PCB 丝印 OUT8（其他功能） |
| 按钮3 | Input6 / U126 / P2.0 | 逻辑 OUT8，PCB 丝印 OUT9（其他功能） |
| 按钮4 | Input7 / U127 / P2.1 | 逻辑 OUT9，PCB 丝印 OUT10（其他功能） |

每次确认触发后，以同一时刻为起点：100 ms 打开逻辑 OUT3（PCB 丝印 OUT4，升降），1000 ms 打开逻辑 OUT4（PCB 丝印 OUT5，罩合拢），1500 ms 打开对应专用动作输出。专用输出保持约 100 ms 后关闭并打开逻辑 OUT6（PCB 丝印 OUT7，吸气）；OUT6 保持约 150 ms 后关闭，再每隔约 150 ms 依次关闭逻辑 OUT4、OUT3。保持和复位间隔从实际 GPIO 写入后起算。

四个按钮互斥，从确认触发到最后关闭 OUT3 均为忙。串口在确认新触发时发送 `Button 1 triggered (Input4)` 至 `Button 4 triggered (Input7)`，每次一行。32 位 Timer0 节拍以无符号差值跨回绕。

外部现场电压只能接对应输入端子及现场 `24GND`，不要直接连接 MCU 引脚。首次测试先断开实际执行器，用安全负载和示波器逐路确认输入、输出极性及动作顺序。此版没有急停、到位或罩闭合反馈，固定延时不能证明机构到位，未完成联锁验收前不要带实际机构运行。

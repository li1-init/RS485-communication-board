# 主程序开发参考：测试基线

每项只收录一份独立 Keil C51 工程和一份对应 HEX。三份工程均已用独立副本重建（0 错误、0 警告），生成的 HEX 与原工程产物一致。三份固件应分别烧录，互不组合；它们是板级行为参考，不是正式控制程序。

| 测试 | 可编辑工程 | 可烧录 HEX | 实板记录 |
|---|---|---|---|
| 光耦输出 | [工程](OptocouplerTest/OptocouplerTest.uvproj) | [HEX](OptocouplerTest/Objects/OptocouplerTest.hex) | 用户报告 12 路均能动作，导通时约 24 V |
| 光耦输入 | [工程](OptocouplerInputTest/OptocouplerInputTest.uvproj) | [HEX](OptocouplerInputTest/Objects/OptocouplerInputTest.hex) | IN6 恢复正常；IN1、IN5 仍有待复测 |
| 四路 AD | [工程](FourChannelAdTest/FourChannelAdTest.uvproj) | [HEX](FourChannelAdTest/Objects/FourChannelAdTest.hex) | ADC1 已有原始码与万用表对照；电压显示版已在 ADC2 上验证读数随输入变化；ADC3、ADC4 仍待逐路加压 |

先看 [三项测试问题复盘与主程序移植要点](三项测试问题复盘与主程序移植要点.md)。各工程的 README 保留完整的引脚表、接线和测试步骤。

Keil 双击打开 `.uvproj`，从左侧 Project 树查看并修改源码。修改后用 Project → Rebuild all target files，HEX 生成在各自的 `Objects` 下。烧录用 STC-ISP，主控为 STC12C5A60S2，标称外部晶振 11.0592 MHz。烧录后释放串口，串口助手选板载 CH340 对应 COM，`9600、8N1、无流控`，程序上电自动运行。输入测试会自动翻转 OUT1，连接负载前确认安全。

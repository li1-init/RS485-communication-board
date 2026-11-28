# 烧录验证程序

`burn_test_main.c` 是一个独立的 STC12C5A60S2 测试入口，不会修改正式工程的 `main.c`。

## Keil 建工程

新建一个 8051 工程，目标器件可选择工程中使用的 `8XC52` 兼容目标，并把官方 `STC12C5A60S2.H` 加入工程。添加 `burn_test_main.c`，使用 11.0592 MHz 晶振，生成 HEX。

也可以复制正式工程的 `RS485_Controller.uvproj` 作为测试工程，然后把源文件列表中的 `main.c` 暂时替换为 `BurnTest\burn_test_main.c`，输出文件名改为 `BurnTest`。测试完成后恢复正式工程的 `main.c`，避免把测试程序误当成正式固件。

## 烧录后检查

1. STC-ISP 选择 `STC12C5A60S2`，晶振选择 11.0592 MHz，加载生成的 `BurnTest.hex`。
2. 使用板载 CH340K 或 H1 下载。两者共用 UART1，不能同时连接两个 USB-TTL。
3. 复位后打开串口工具，选择 9600、8N1。应看到：

   ```text
   STC12C5A60S2 BURN TEST
   TEST OUT1=ON
   TEST OUT1=OFF
   ```

4. 不接负载时，用万用表测 `OUT1` 对 `24GND`。输出开启时应接近现场电源，关闭时不应继续输出现场电压。
5. 首次测试建议给现场域接 12 V，并只接 LED 串限流电阻或 10～50 mA 小负载。确认方向后再接继电器。

该程序只验证 MCU 能运行、UART1 能发送和 OUT1 控制链路能动作。它不验证 RS485 协议、四路 ADC 和 12 路输入。

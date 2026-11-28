# 上位机测试程序

- `CommTest-v2-dynamic.hex` 是当前联调版本（`0x0202`）。烧录后，上位机四路模拟 AD 读数应周期性变化。实板显示待验收。
- `CommTest.hex` 是固定模拟数据版（`0x0201`），已通过板载 USB 通信和上位机安全初始化。
- `BurnTest.hex` 是早期的烧录验证程序，会切换实际 OUT1。
- `ModbusMonitor-RTS-Fix/ModbusMonitor.exe` 是已部署 Qt 运行库的 RTS 修复版上位机。同名 ZIP 是完整免安装包。
- `CommTestProject/CommTest.uvproj` 和 `BurnTestProject/BurnTest.uvproj` 是对应的 Keil 源码工程。
- `RS485-联调记录.md` 记录了烧录步骤、协议、验收进度及 Git 标签。项目根仓库的 `commtest-v1-fixed` 和 `commtest-v2-dynamic` 保存了两个通信固件的源码版本。

# RS485 / Modbus RTU 上位机（C++ / Qt 6）

Windows 桌面端 Modbus RTU 监控软件，使用 **C++20 + Qt 6 Widgets** 编写，面向 **Windows 10 / 11 64 位**。

## 功能概览

- Modbus RTU 协议：CRC16、请求组帧、寄存器/位响应、异常响应校验
- Windows 原生串口后端（Win32 `CreateFileW` / `ReadFile`，不依赖 Qt SerialPort）
- 4 路 AD 采集：原始值、5 次采样平均、电压换算、状态字
- 12 路输入、12 路输出、5 路命令状态实时显示
- FC05 单线圈写入与确认
- 自动规则：阈值、回差、持续时间、重复写保护、目标冲突保护；故障态下按采集周期定时重试，不会永久锁死
- 规则「目标通道序号」在界面按 1 起显示（数据库中仍按 0 基存储）
- 参数设置区分「通信参数」与「仅本地参数」：只改仅本地参数不再关闭输出、不再重连
- 历史记录：SQLite `modbus_monitor.db` + 每日 CSV（data / logs）
- 采样/事件由单一存储线程串行落库（一个 SQLite 连接 + 批量事务），历史查询/导出/清理也在该线程执行；历史记录页异步刷新，界面不卡顿
- 内置演示模式（无硬件即可验证全部功能）
- 采集在独立工作线程，串口无响应不阻塞界面；COM 口扫描同样在后台执行
- 退出程序/断开连接时，输出安全关闭有总时限，界面最多阻塞约 3 秒
- 单实例运行；历史数据自动保留最近 90 天

### 与 STC12C5A60S2 固件的协议映射

默认配置已经与交付包的 51 固件对齐：

| 数据 | Modbus 映射 |
|---|---|
| 4 路 AD，每路 5 个原始值，加 1 个状态字 | FC04，地址 0～20 |
| 12 路物理隔离输入 IN1～IN12 | FC02，地址 12～23 |
| 12 路输出状态：直接输出 OUT1～OUT6 + 内部逻辑 OUT7～OUT12 | FC01，地址 0～11 |
| 5 路软件命令状态 | FC01，地址 12～16 |
| 直接输出 OUT1～OUT6 | FC05，写线圈 0～5 |
| 5 路软件命令 | FC05，写线圈 12～16 |

默认参数：从站 1、9600 bit/s、8N1、采集周期 2000 ms、超时 500 ms。
固件同时提供 FC02 地址 0～11 的兼容映射，但新上位机默认不再把命令位混入物理输入列表。

## 目录结构

```text
ModbusMonitor_C++Qt版/
├── 00_程序_免安装版\
│   └── ModbusMonitor\              可直接双击运行的完整程序（含 Qt 运行库）
├── 01_安装程序\
│   └── 安装 RS485 Modbus 上位机.exe  客户安装包（含卸载程序）
├── 02_完整源码\
│   ├── src\                        C++ 源码
│   │   ├── main.cpp
│   │   ├── core\                  协议、串口、采集、规则、配置、存储
│   │   └── ui\                    主窗口与四个页面
│   ├── resources\                 QSS 主题、图标、配置默认值、manifest、版本信息
│   ├── tests\                     27 项 QtTest 单元测试（QTest 统计 29）
│   ├── cmake\                     部署脚本
│   ├── installer\                 安装程序 C# 源码（Setup.cs / Uninstall.cs / 构建脚本）
│   ├── licenses\                  第三方组件许可
│   ├── CMakeLists.txt
│   ├── build.ps1                  一键构建（自动探测 Qt / 编译 / 测试 / 部署）
│   └── run.ps1                    启动已构建程序
├── 03_说明文档\
│   ├── 客户使用说明.txt
│   ├── 编译与二次开发指南.md
│   └── 配色预览\                  4 套配色截图
└── 版本说明.txt
```

## 快速开始（客户）

1. 安装：双击 `01_安装程序\安装 RS485 Modbus 上位机.exe`，按向导完成；桌面会生成快捷方式。
2. 免安装：直接双击 `00_程序_免安装版\ModbusMonitor\ModbusMonitor.exe`。
3. 没有硬件时：点界面上的「演示模式」即可查看完整效果。

## 二次开发（开发者）

### 环境要求

| 组件 | 版本 |
|---|---|
| Windows | 10 / 11，64 位 |
| Qt | 6.5+（本项目用 6.10.2 MinGW 64-bit） |
| 编译器 | MinGW-w64 GCC 13.1（与 Qt 套件匹配） |
| CMake | 3.21+ |
| Ninja | 任意近期版本 |
| PowerShell | 5.1+ |

### 一键构建

```powershell
cd 02_完整源码
.\build.ps1
```

`build.ps1` 会自动：

1. 探测 Qt（`D:\Qt\6.10.2\mingw_64` 等常见路径）与匹配的 MinGW（优先 GCC 13）；
2. 把源码同步到纯 ASCII 的构建目录（Qt 6 的 moc 无法处理中文路径）；
3. CMake + Ninja 编译 Release；
4. 运行 27 项单元测试（QTest 把 initTestCase/cleanupTestCase 计入，日志显示 29）；
5. 部署 Qt DLL / 插件到 `dist\ModbusMonitor`。

指定路径示例：

```powershell
.\build.ps1 -QtRoot "C:\Qt\6.10.2\mingw_64" -QtTools "C:\Qt\Tools\mingw1310_64"
```

### 用 Qt Creator 打开

双击 `open-project.bat`，或直接用 Qt Creator 打开 `CMakeLists.txt`。

> 注意：Qt Creator 的构建目录必须选纯 ASCII 路径（例如 `C:\build\ModbusMonitorCpp`），
> 否则 Qt 6 的 moc 会因中文路径报 `Invalid argument`。`build.ps1` 已自动处理这一点。

### 运行测试

```powershell
cd 02_完整源码
.\build.ps1        # 构建时会自动跑测试
```

### 常用修改位置

| 需求 | 文件 |
|---|---|
| 界面配色 / 控件样式 | `resources\style-blue.qss`（默认）、`style-teal.qss` 等 |
| 配色试看（出截图用） | 在 EXE 同目录放 `theme-preview.txt`，内容写 `teal` / `graphite` / `warm` 即可切换（默认蓝色不用写）；`build.ps1` 部署到 `dist` 时会自动删除该文件，正式分发不会带上 |
| 数字框上下箭头 | `resources\arrow-up.svg` / `arrow-down.svg`，样式见 qss 的 `QSpinBox::up-arrow` |
| 应用图标 | `resources\modbus.ico`（同时用于 EXE 与安装包） |
| 默认参数 | `resources\config.default.json` |
| Modbus 协议 | `src\core\modbusrtu.cpp` |
| 串口通信 | `src\core\serialchannel.cpp` |
| 采集调度 / 重连 | `src\core\monitorcontroller.cpp` |
| 自动规则 | `src\core\ruleengine.cpp` |
| 数据存储 / 清理 | `src\core\storage.cpp` |
| 主界面 | `src\ui\mainwindow.cpp` |
| 各页面 | `src\ui\monitorpage.cpp` / `rulespage.cpp` / `recordspage.cpp` / `settingspage.cpp` |
| 版本号 | `CMakeLists.txt`（project VERSION）与 `resources\version.rc` |

### 重新打包安装程序

修改并重新 `build.ps1` 之后：

```powershell
.\installer\build-installer.ps1
```

会重新生成 `安装包\安装 RS485 Modbus 上位机.exe`（单文件、内嵌运行库与卸载程序）。
需要 Windows PowerShell 5.1 与 .NET Framework 4.x（Win10/11 自带）。

### 重新组装客户交付包

```powershell
.\build.ps1                    # 生成 dist\ModbusMonitor
.\installer\build-installer.ps1 # 生成 安装包\...exe
.\package-delivery.ps1         # 组装 客户交付包\ 并重新压缩交付 zip
```

`package-delivery.ps1` 会先校验 `dist` 里的 EXE 不早于最新源码（防止把旧构建打进交付包），
再重建交付包的 `00_程序_免安装版` / `01_安装程序` / `02_完整源码` / `03_说明文档` 四个目录，
保留顶层的 `开始阅读.txt` 与 `版本说明.txt`，最后打印程序、安装包与 zip 的 SHA-256。
交付 zip 必须由该脚本生成，不要手工压缩。

## 数据目录

程序不会写 EXE 同目录，用户数据位于：

```text
%LOCALAPPDATA%\ModbusProject\ModbusMonitorCpp\ModbusMonitorCpp\
├── config.json
├── modbus_monitor.db
├── data\
└── logs\
```

卸载只删除程序本体，不删除该目录。

存储方式：采样与事件由单一存储线程串行写入（只用一个 SQLite 连接 + 批量事务），
历史查询、导出与过期清理也在该线程执行；历史记录页异步刷新，因此界面不会因为
落库或大查询而卡顿。

## 跨平台说明

本项目当前以 Windows 为目标（Win32 串口后端）。源码结构已按跨平台组织：
在 Linux/macOS 上若安装 Qt SerialPort，`serialchannel.cpp` 会自动启用 Qt 原生串口实现；
但界面与部署脚本仍需按平台单独适配，Windows 的 EXE 不能直接在 Linux/macOS 运行。

## 许可

- 工程自有源码：按交付约定归客户/项目作者所有。
- 第三方：Qt 6（LGPL-3.0）、MinGW 运行库（GPLv3 + GCC Runtime Exception）、SQLite（Public Domain）。
  详见 `licenses\第三方组件与许可声明.txt` 与 `licenses\LGPL-3.0.txt`。

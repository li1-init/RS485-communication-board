#Requires -Version 5.1
<#
.SYNOPSIS
    启动已构建的 RS485 / Modbus RTU 上位机。
.PARAMETER Demo
    以演示模式启动（无需真实硬件）。
.EXAMPLE
    .\run.ps1
    .\run.ps1 -Demo
#>
param([switch]$Demo)

$exe = Join-Path $PSScriptRoot "dist\ModbusMonitor\ModbusMonitor.exe"
if (-not (Test-Path -LiteralPath $exe)) {
    throw "尚未构建。请先运行 .\build.ps1（详见 01_说明文档\编译与二次开发指南.md）。"
}
if ($Demo) { & $exe --demo } else { & $exe }
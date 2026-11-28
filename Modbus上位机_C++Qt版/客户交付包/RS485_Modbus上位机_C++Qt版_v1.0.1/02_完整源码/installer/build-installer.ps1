#Requires -Version 5.1
<#
.SYNOPSIS
    构建“安装 RS485 Modbus 上位机.exe”（单文件安装程序）。
.DESCRIPTION
    1. 把 dist\ModbusMonitor 打包成 zip（内嵌为安装包资源）
    2. 编译带黑底白 M 图标的卸载程序
    3. 编译单文件安装程序（向导式、纯托管 .NET Framework 4.x）
    4. 输出到“安装包”目录
.NOTES
    需要 Windows PowerShell 5.1+ 与 .NET Framework 4.x（Windows 10/11 自带）。
    本脚本只用于开发者重新打包，客户电脑不需要。
#>
param(
    [string]$ProjectDirectory = (Split-Path -Parent $PSScriptRoot),
    [string]$FrameworkDirectory = ""
)

$ErrorActionPreference = "Continue"

function Write-Step([string]$Text) { Write-Host ""; Write-Host ("==> " + $Text) -ForegroundColor Cyan }

$project = $ProjectDirectory
$installerSource = Join-Path $project "installer"
$dist = Join-Path $project "dist\ModbusMonitor"
$ico = Join-Path $project "resources\modbus.ico"
$logo = Join-Path $installerSource "assets\SetupLogo.png"
$buildTmp = Join-Path $installerSource "build"
$outDir = Join-Path $project "安装包"

# .NET Framework 4.x 的 csc.exe 位置随系统位数/版本不同：优先 Framework64，
# 回退 Framework（32 位系统或仅安装 32 位框架时）。不再硬编码单一路径，
# 找不到时给出明确报错，避免 $fw 为空导致后续 /r: 参数静默失败。
$fwCandidates = @()
if ($FrameworkDirectory) { $fwCandidates += $FrameworkDirectory }
$fwCandidates += @(
    (Join-Path $env:WINDIR "Microsoft.NET\Framework64\v4.0.30319"),
    (Join-Path $env:WINDIR "Microsoft.NET\Framework\v4.0.30319")
)
$fw = ""
foreach ($cand in $fwCandidates) {
    if ($cand -and (Test-Path -LiteralPath (Join-Path $cand "csc.exe"))) { $fw = $cand; break }
}
$csc = if ($fw) { Join-Path $fw "csc.exe" } else { "" }

Write-Step "检查依赖"
if (-not (Test-Path -LiteralPath (Join-Path $dist "ModbusMonitor.exe"))) { throw "未找到 dist\ModbusMonitor\ModbusMonitor.exe，请先运行 .\build.ps1" }
if (-not $csc) {
    throw ("未找到 .NET Framework 4.x 编译器 csc.exe。已检查：`r`n  " + ($fwCandidates -join "`r`n  ") +
           "`r`n请安装 .NET Framework 4.x（Windows 10/11 自带），或用 -FrameworkDirectory 指定其所在目录。")
}
if (-not (Test-Path -LiteralPath $ico)) { throw "未找到图标 resources\modbus.ico" }
if (-not (Test-Path -LiteralPath (Join-Path $installerSource "Setup.cs"))) { throw "未找到 installer\Setup.cs" }
if (-not (Test-Path -LiteralPath (Join-Path $installerSource "Uninstall.cs"))) { throw "未找到 installer\Uninstall.cs" }
Write-Host ("    csc: " + $csc)

if (Test-Path -LiteralPath $buildTmp) { Remove-Item -LiteralPath $buildTmp -Recurse -Force }
New-Item -ItemType Directory -Path $buildTmp -Force | Out-Null

Write-Step "打包程序文件"
Add-Type -AssemblyName System.IO.Compression,System.IO.Compression.FileSystem
$staging = Join-Path $buildTmp "staging"
New-Item -ItemType Directory -Path $staging -Force | Out-Null
Get-ChildItem -LiteralPath $dist -Force | ForEach-Object {
    Copy-Item -LiteralPath $_.FullName -Destination $staging -Recurse -Force
}
$preview = Join-Path $staging "theme-preview.txt"
if (Test-Path -LiteralPath $preview) { Remove-Item -LiteralPath $preview -Force }
$appZip = Join-Path $buildTmp "Payload.zip"
[System.IO.Compression.ZipFile]::CreateFromDirectory($staging, $appZip, [System.IO.Compression.CompressionLevel]::Optimal, $false)
Write-Host ("    Payload: {0:N1} MB" -f ((Get-Item $appZip).Length / 1MB))

Write-Step "编译卸载程序"
$uninstallExe = Join-Path $buildTmp "Uninstall.exe"
$LASTEXITCODE = 0
& $csc /nologo /target:winexe /platform:anycpu /optimize+ "/win32icon:$ico" `
    "/resource:$ico,UninstallIcon.ico" `
    "/out:$uninstallExe" `
    "/r:$fw\System.dll" "/r:$fw\System.Core.dll" "/r:$fw\System.Drawing.dll" `
    "/r:$fw\System.Windows.Forms.dll" `
    (Join-Path $installerSource "Uninstall.cs")
if ($LASTEXITCODE -ne 0) { throw "卸载程序编译失败（csc 退出码 $LASTEXITCODE）" }

Write-Step "编译安装程序"
$setupExe = Join-Path $buildTmp "Setup.exe"
$LASTEXITCODE = 0
& $csc /nologo /target:winexe /platform:anycpu /optimize+ "/win32icon:$ico" `
    "/resource:$appZip,Payload.zip" `
    "/resource:$uninstallExe,Uninstall.exe" `
    "/resource:$logo,SetupLogo.png" `
    "/resource:$ico,SetupIcon.ico" `
    "/out:$setupExe" `
    "/r:$fw\System.dll" "/r:$fw\System.Core.dll" "/r:$fw\System.Drawing.dll" `
    "/r:$fw\System.Windows.Forms.dll" "/r:$fw\System.IO.Compression.dll" "/r:$fw\System.IO.Compression.FileSystem.dll" `
    (Join-Path $installerSource "Setup.cs")
if ($LASTEXITCODE -ne 0) { throw "安装程序编译失败（csc 退出码 $LASTEXITCODE）" }

Write-Step "输出交付文件"
New-Item -ItemType Directory -Path $outDir -Force | Out-Null
$final = Join-Path $outDir "安装 RS485 Modbus 上位机.exe"
Copy-Item -LiteralPath $setupExe -Destination $final -Force
Write-Host ("    安装程序: " + $final + "  ({0:N1} MB)" -f ((Get-Item $final).Length / 1MB))
Get-FileHash -LiteralPath $final -Algorithm SHA256 | Format-List Algorithm, Hash, Path
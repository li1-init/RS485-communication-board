#Requires -Version 5.1
<#
.SYNOPSIS
    RS485 / Modbus RTU 上位机（C++ / Qt 6）一键构建脚本

.DESCRIPTION
    编译 Release 版本、运行单元测试，并把可执行文件与 Qt 运行库部署到 dist\ModbusMonitor。

    Qt 6 的 moc 在 Windows 上无法处理包含中文等非 ASCII 字符的路径。
    因此脚本会把源码同步到纯 ASCII 的临时构建目录再编译，源码目录本身可以放在任何位置。

.PARAMETER QtRoot
    Qt 6 的 mingw_64 目录，例如 D:\Qt\6.10.2\mingw_64。不传时自动探测。

.PARAMETER QtTools
    MinGW 工具链目录，例如 D:\Qt\Tools\mingw1310_64。不传时自动匹配 Qt 版本。

.PARAMETER BuildDirectory
    纯 ASCII 构建目录，默认 C:\build\ModbusMonitorCpp。

.EXAMPLE
    .\build.ps1
    .\build.ps1 -QtRoot D:\Qt\6.10.2\mingw_64 -QtTools D:\Qt\Tools\mingw1310_64

.NOTES
    需要 Qt 6.5+（MinGW 64-bit）、CMake 3.21+、Ninja、PowerShell 5.1+。
#>
param(
    [string]$QtRoot = "",
    [string]$QtTools = "",
    [string]$CMake = "",
    [string]$Ninja = "",
    [string]$BuildDirectory = "C:\build\ModbusMonitorCpp"
)

$ErrorActionPreference = "Continue"
# 外部工具（cmake/ninja）的 stderr 往往是正常警告（例如缺少可选组件），
# 不能因此中断构建；统一用退出码判断成功与否。

function Write-Step([string]$Text) { Write-Host ""; Write-Host ("==> " + $Text) -ForegroundColor Cyan }
function Find-FirstExisting([string[]]$Candidates) {
    foreach ($c in $Candidates) { if ($c -and (Test-Path -LiteralPath $c)) { return $c } }
    return ""
}

# ------------------------------------------------------------- Qt / 工具探测
function Resolve-QtRoot([string]$Explicit) {
    if ($Explicit) {
        if (-not (Test-Path -LiteralPath $Explicit)) { throw "指定的 QtRoot 不存在：$Explicit" }
        return $Explicit
    }
    $candidates = @()
    if ($env:QTDIR) { $candidates += $env:QTDIR }
    foreach ($drive in @("C", "D", "E", "F")) {
        $qtBase = "$($drive):\Qt"
        if (-not (Test-Path -LiteralPath $qtBase)) { continue }
        Get-ChildItem -LiteralPath $qtBase -Directory -ErrorAction SilentlyContinue |
            ForEach-Object {
                if ($_.Name -match '^6\.') {
                    $cand = Join-Path $_.FullName "mingw_64"
                    if (Test-Path -LiteralPath (Join-Path $cand "bin\windeployqt.exe")) { $candidates += $cand }
                }
            }
    }
    if ($candidates.Count -eq 0) { return "" }
    return ($candidates | Sort-Object -Descending | Select-Object -First 1)
}

function Resolve-MingwForQt([string]$Explicit, [string]$QtRootPath) {
    if ($Explicit) {
        if (-not (Test-Path -LiteralPath $Explicit)) { throw "指定的 QtTools 不存在：$Explicit" }
        return $Explicit
    }
    # Qt 6.10 的 mingw_64 需要 GCC 13 系列；优先匹配 mingw1310 / mingw13xx
    $qtVersion = ""
    if ($QtRootPath -match '(\d+\.\d+\.\d+)') { $qtVersion = $matches[1] }
    $qtBase = Split-Path (Split-Path $QtRootPath -Parent) -Parent
    $toolsBase = Join-Path $qtBase "Tools"
    $candidates = @()
    if (Test-Path -LiteralPath $toolsBase) {
        $candidates = Get-ChildItem -LiteralPath $toolsBase -Directory -ErrorAction SilentlyContinue |
            Where-Object { $_.Name -like "mingw*_64" }
    }
    if ($candidates.Count -eq 0) { return "" }
    # 依据 Qt 主版本选择：Qt 6.8+ 使用 GCC 13；优先 mingw1310，其次其它 13xx，再退而求其次最高版本
    $preferred = $candidates | Where-Object { $_.Name -match '^mingw13' } | Sort-Object Name -Descending
    if ($preferred.Count -gt 0) { return $preferred[0].FullName }
    return ($candidates | Sort-Object Name -Descending | Select-Object -First 1).FullName
}

Write-Step "探测构建工具"

$QtRoot = Resolve-QtRoot $QtRoot
if (-not $QtRoot) { throw "未找到 Qt 6（mingw_64）。请安装 Qt 6.5+ 或使用 -QtRoot 指定。" }

$QtTools = Resolve-MingwForQt $QtTools $QtRoot
if (-not $QtTools -or -not (Test-Path -LiteralPath (Join-Path $QtTools "bin\g++.exe"))) {
    throw "未找到可用的 MinGW 工具链。请使用 -QtTools 指定（需与 Qt 的编译器版本匹配）。"
}

if (-not $CMake) {
    $CMake = Find-FirstExisting @(
        (Join-Path $QtTools "..\..\Tools\CMake_64\bin\cmake.exe"),
        "C:\Program Files\CMake\bin\cmake.exe",
        "C:\Program Files (x86)\CMake\bin\cmake.exe"
    )
}
if (-not $CMake) { $c = Get-Command cmake.exe -ErrorAction SilentlyContinue; if ($c) { $CMake = $c.Source } }
if (-not $CMake -or -not (Test-Path -LiteralPath $CMake)) { throw "未找到 CMake 3.21+，请使用 -CMake 指定。" }

if (-not $Ninja) {
    $qtBase = Split-Path (Split-Path $QtRoot -Parent) -Parent
    $Ninja = Find-FirstExisting @(
        (Join-Path $qtBase "Tools\Ninja\ninja.exe"),
        "C:\Ninja\ninja.exe"
    )
}
if (-not $Ninja) { $c = Get-Command ninja.exe -ErrorAction SilentlyContinue; if ($c) { $Ninja = $c.Source } }
if (-not $Ninja -or -not (Test-Path -LiteralPath $Ninja)) { throw "未找到 Ninja，请使用 -Ninja 指定。" }

# 校验编译器版本与 Qt 是否匹配
$gxxVersion = (& (Join-Path $QtTools "bin\g++.exe") -dumpversion 2>$null | Out-String).Trim()
Write-Host ("    Qt      : " + $QtRoot)
Write-Host ("    MinGW   : " + $QtTools + "  (g++ " + $gxxVersion + ")")
Write-Host ("    CMake   : " + $CMake)
Write-Host ("    Ninja   : " + $Ninja)
Write-Host ("    构建目录: " + $BuildDirectory)
if ($gxxVersion -match '^(\d+)\.' -and [int]$matches[1] -lt 13 -and $QtRoot -match '6\.(9|10|11)') {
    throw ("Qt $($QtRoot) 需要 GCC 13+，但当前工具链为 g++ $gxxVersion。请用 -QtTools 指定 mingw1310_64，例如 D:\Qt\Tools\mingw1310_64。")
}

$asciiPattern = '^[A-Za-z]:[\\/][A-Za-z0-9_. \-\\/]*$'
if ($BuildDirectory -notmatch $asciiPattern) { throw "构建目录必须是纯 ASCII 路径：$BuildDirectory" }

# ------------------------------------------------------------- 同步源码到 ASCII 目录
$sourceDirectory = $PSScriptRoot
$asciiSource = Join-Path $BuildDirectory "src-snapshot"
Write-Step "同步源码到 ASCII 构建目录（Qt moc 不支持中文路径）"
if (Test-Path -LiteralPath $asciiSource) { Remove-Item -LiteralPath $asciiSource -Recurse -Force -ErrorAction SilentlyContinue }
New-Item -ItemType Directory -Path $asciiSource -Force | Out-Null
# 排除目录：构建/中间产物与交付物都不应进入 ASCII 快照。
# 客户交付包 与 installer\build 是交付/打包产物（installer\build 内含
# Setup.exe / Payload.zip / staging），会把快照撑大且与编译无关。
$excludeDirs = @("dist", "build", "work", "安装包", "客户交付包", ".git", ".vs", "out")
Get-ChildItem -LiteralPath $sourceDirectory -Force | Where-Object {
    $_.PSIsContainer -and $excludeDirs -notcontains $_.Name
} | ForEach-Object {
    Copy-Item -LiteralPath $_.FullName -Destination (Join-Path $asciiSource $_.Name) -Recurse -Force
}
# 顶层文件排除 *.user / *.log，以及交付用的 *.zip（根目录的完整交付包有 30+ MB）。
# 源码目录里没有任何顶层 .zip 文件，因此不会误排除源码。
Get-ChildItem -LiteralPath $sourceDirectory -File -Force | Where-Object {
    $_.Name -notlike "*.user" -and $_.Name -notlike "*.log" -and $_.Name -notlike "*.zip"
} | ForEach-Object {
    Copy-Item -LiteralPath $_.FullName -Destination (Join-Path $asciiSource $_.Name) -Force
}
# installer\build 是二级目录，顶层白/黑名单覆盖不到，拷贝后单独清理。
foreach ($nestedExclude in @("dist", "installer\build")) {
    $nestedPath = Join-Path $asciiSource $nestedExclude
    if (Test-Path -LiteralPath $nestedPath) {
        Remove-Item -LiteralPath $nestedPath -Recurse -Force -ErrorAction SilentlyContinue
    }
}
Write-Host ("    快照目录: " + $asciiSource)

$env:Path = (Join-Path $QtRoot "bin") + ";" + (Join-Path $QtTools "bin") + ";" + (Split-Path $Ninja) + ";" + $env:Path

# ------------------------------------------------------------- 配置与编译
Write-Step "配置 CMake"
$configureArgs = @(
    "-S", $asciiSource,
    "-B", $BuildDirectory,
    "-G", "Ninja",
    "-DCMAKE_BUILD_TYPE=Release",
    "-DCMAKE_PREFIX_PATH=$QtRoot",
    "-DCMAKE_CXX_COMPILER=$QtTools\bin\g++.exe",
    "-DCMAKE_MAKE_PROGRAM=$Ninja"
)
& $CMake @configureArgs 2>&1 | ForEach-Object { Write-Host $_ }
$configureExit = $LASTEXITCODE
if ($configureExit -ne 0 -and
    (Test-Path -LiteralPath (Join-Path $BuildDirectory "CMakeCache.txt"))) {
    $recoveryDirectory = $BuildDirectory + "-recovery"
    Write-Warning "检测到旧 CMake 缓存且配置失败，改用新构建目录：$recoveryDirectory"
    $recoveryArgs = @(
        "-S", $asciiSource,
        "-B", $recoveryDirectory,
        "-G", "Ninja",
        "-DCMAKE_BUILD_TYPE=Release",
        "-DCMAKE_PREFIX_PATH=$QtRoot",
        "-DCMAKE_CXX_COMPILER=$QtTools\bin\g++.exe",
        "-DCMAKE_MAKE_PROGRAM=$Ninja"
    )
    & $CMake @recoveryArgs 2>&1 | ForEach-Object { Write-Host $_ }
    $configureExit = $LASTEXITCODE
    if ($configureExit -eq 0) {
        $BuildDirectory = $recoveryDirectory
        Write-Host ("    已切换到构建目录: " + $BuildDirectory)
    }
}
if ($configureExit -ne 0) {
    throw "CMake 配置失败。可删除构建目录后重试，或使用 -BuildDirectory 指定新的 ASCII 路径。"
}

Write-Step "编译 Release"
& $CMake --build $BuildDirectory --parallel 4 2>&1 | ForEach-Object { Write-Host $_ }
if ($LASTEXITCODE -ne 0) { throw "编译失败。" }

# ------------------------------------------------------------- 单元测试
Write-Step "运行单元测试"
$oldPlatform = $env:QT_QPA_PLATFORM
$env:QT_QPA_PLATFORM = "offscreen"
$testExe = Join-Path $BuildDirectory "modbus_core_tests.exe"
$testLog = Join-Path $BuildDirectory "tests.txt"
# $ErrorActionPreference 为 Continue：测试 EXE 缺失时 & 只产生非终止错误，
# $LASTEXITCODE 会残留上一步（cmake --build）的 0，从而被误判为“测试通过”。
# 因此先校验 EXE 存在，再显式重置退出码，最后严格按退出码判定。
if (-not (Test-Path -LiteralPath $testExe -PathType Leaf)) {
    $env:QT_QPA_PLATFORM = $oldPlatform
    throw "未找到单元测试程序 $testExe，测试未运行（编译是否产出 modbus_core_tests 目标？）"
}
$LASTEXITCODE = 0
& $testExe -o $testLog -txt 2>&1 | ForEach-Object { Write-Host $_ }
$testExit = $LASTEXITCODE
$env:QT_QPA_PLATFORM = $oldPlatform
if (Test-Path -LiteralPath $testLog) {
    Get-Content -LiteralPath $testLog | Select-Object -Last 3 | ForEach-Object { Write-Host ("    " + $_) }
}
if ($null -eq $testExit) { throw "单元测试未产生退出码，视为失败，详见 $testLog" }
if ($testExit -ne 0) { throw "单元测试失败（退出码 $testExit），详见 $testLog" }

# ------------------------------------------------------------- 部署到 dist
Write-Step "部署到 dist\ModbusMonitor"
$dist = Join-Path $sourceDirectory "dist\ModbusMonitor"
if (Test-Path -LiteralPath $dist) { Remove-Item -LiteralPath $dist -Recurse -Force }
New-Item -ItemType Directory -Path $dist -Force | Out-Null

Copy-Item -LiteralPath (Join-Path $BuildDirectory "ModbusMonitor.exe") -Destination $dist -Force
foreach ($name in @("Qt6Concurrent.dll", "Qt6Core.dll", "Qt6Gui.dll",
                    "Qt6Network.dll", "Qt6Sql.dll",
                    "Qt6Svg.dll", "Qt6Widgets.dll", "libgcc_s_seh-1.dll",
                    "libstdc++-6.dll", "libwinpthread-1.dll")) {
    $candidate = Join-Path $BuildDirectory $name
    if (Test-Path -LiteralPath $candidate) { Copy-Item -LiteralPath $candidate -Destination $dist -Force }
}
foreach ($folder in @("generic", "iconengines", "imageformats", "networkinformation",
                      "platforms", "sqldrivers", "styles", "tls")) {
    $candidate = Join-Path $BuildDirectory $folder
    if (Test-Path -LiteralPath $candidate) { Copy-Item -LiteralPath $candidate -Destination $dist -Recurse -Force }
}
if (Test-Path -LiteralPath (Join-Path $dist "theme-preview.txt")) {
    Remove-Item -LiteralPath (Join-Path $dist "theme-preview.txt") -Force
}

Write-Step "构建完成"
Write-Host ("    可执行文件: " + (Join-Path $dist "ModbusMonitor.exe"))
Write-Host ("    测试报告  : " + $testLog)
Write-Host ""
Write-Host "提示：分发时请整体拷贝 dist\ModbusMonitor 文件夹（含 Qt DLL 与插件目录）。" -ForegroundColor DarkGray

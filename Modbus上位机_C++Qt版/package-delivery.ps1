#Requires -Version 5.1
<#
.SYNOPSIS
    组装客户交付包（客户交付包\RS485_Modbus上位机_C++Qt版_v<版本>\）与同名 zip。

.DESCRIPTION
    必须先运行：
      .\build.ps1                       生成 dist\ModbusMonitor
      .\installer\build-installer.ps1   生成 安装包\安装 RS485 Modbus 上位机.exe
    本脚本只做组装与校验，不编译、不改源码，并且会检查 dist 里的 EXE 是否比
    最新源码还旧——历史上出现过“根目录交付 zip 是旧构建、与文档哈希不一致”的问题，
    这里用新鲜度校验把它挡住。

    顶层的 开始阅读.txt / 版本说明.txt 会被保留（只重建 00~03 四个子目录）。

.EXAMPLE
    .\package-delivery.ps1
    .\package-delivery.ps1 -SkipZip     只组装目录，不重新压缩 zip
#>
param(
    [string]$ProjectDirectory = $PSScriptRoot,
    [switch]$SkipZip
)

$ErrorActionPreference = "Stop"

function Write-Step([string]$Text) { Write-Host ""; Write-Host ("==> " + $Text) -ForegroundColor Cyan }

$project = (Resolve-Path -LiteralPath $ProjectDirectory).Path

# 版本号以 CMakeLists.txt 的 project(... VERSION x.y.z) 为唯一来源
$version = "1.0.0"
$cmakeText = Get-Content -LiteralPath (Join-Path $project "CMakeLists.txt") -Raw
if ($cmakeText -match 'project\(\s*\w+\s+VERSION\s+([0-9]+\.[0-9]+\.[0-9]+)') {
    $version = $matches[1]
}

$packageName = "RS485_Modbus上位机_C++Qt版_v$version"
$target = Join-Path (Join-Path $project "客户交付包") $packageName
$zipPath = Join-Path $project ($packageName + "_完整交付包.zip")

$dist = Join-Path $project "dist\ModbusMonitor"
$distExe = Join-Path $dist "ModbusMonitor.exe"
$installer = Join-Path $project "安装包\安装 RS485 Modbus 上位机.exe"

Write-Step "检查产物"
if (-not (Test-Path -LiteralPath $distExe)) {
    throw "未找到 $distExe，请先运行 .\build.ps1"
}
if (-not (Test-Path -LiteralPath $installer)) {
    throw "未找到 $installer，请先运行 .\installer\build-installer.ps1"
}

$sourceFiles = @()
$sourceFiles += Get-ChildItem -LiteralPath (Join-Path $project "src") -Recurse -File
$sourceFiles += Get-ChildItem -LiteralPath (Join-Path $project "resources") -Recurse -File
$sourceFiles += Get-ChildItem -LiteralPath (Join-Path $project "tests") -Recurse -File
$newest = $sourceFiles | Sort-Object LastWriteTime -Descending | Select-Object -First 1
$exeTime = (Get-Item -LiteralPath $distExe).LastWriteTime
if ($newest -and $newest.LastWriteTime -gt $exeTime.AddSeconds(1)) {
    throw ("dist 里的 EXE（{0}）比最新源码（{1}，{2}）还旧，请先重新运行 .\build.ps1" -f `
        $exeTime, $newest.Name, $newest.LastWriteTime)
}
Write-Host ("    程序  : {0}  ({1})" -f $distExe, $exeTime)
Write-Host ("    安装包: {0}" -f $installer)

Write-Step "重建交付目录 00~03"
New-Item -ItemType Directory -Path $target -Force | Out-Null
foreach ($name in @("00_程序_免安装版", "01_安装程序", "02_完整源码", "03_说明文档")) {
    $path = Join-Path $target $name
    if (Test-Path -LiteralPath $path) { Remove-Item -LiteralPath $path -Recurse -Force }
    New-Item -ItemType Directory -Path $path -Force | Out-Null
}

# 00 免安装版：整个 dist 目录，去掉配色预览用的临时文件
$portable = Join-Path $target "00_程序_免安装版\ModbusMonitor"
New-Item -ItemType Directory -Path $portable -Force | Out-Null
Get-ChildItem -LiteralPath $dist -Force | ForEach-Object {
    Copy-Item -LiteralPath $_.FullName -Destination $portable -Recurse -Force
}
$preview = Join-Path $portable "theme-preview.txt"
if (Test-Path -LiteralPath $preview) { Remove-Item -LiteralPath $preview -Force }

# 01 安装程序
Copy-Item -LiteralPath $installer -Destination (Join-Path $target "01_安装程序") -Force

# 02 完整源码（不含 installer\build 中间产物）
$sourceTarget = Join-Path $target "02_完整源码"
foreach ($name in @("src", "resources", "tests", "cmake", "installer", "licenses")) {
    $from = Join-Path $project $name
    if (Test-Path -LiteralPath $from) {
        Copy-Item -LiteralPath $from -Destination $sourceTarget -Recurse -Force
    }
}
foreach ($name in @("CMakeLists.txt", "build.ps1", "run.ps1", "open-project.bat",
                    "README.md", "VALIDATION.md", ".gitignore", "package-delivery.ps1")) {
    $from = Join-Path $project $name
    if (Test-Path -LiteralPath $from) {
        Copy-Item -LiteralPath $from -Destination $sourceTarget -Force
    }
}
$sourceBuild = Join-Path $sourceTarget "installer\build"
if (Test-Path -LiteralPath $sourceBuild) { Remove-Item -LiteralPath $sourceBuild -Recurse -Force }

# 03 说明文档：文档 + 许可 + 配色预览
$docsTarget = Join-Path $target "03_说明文档"
Get-ChildItem -LiteralPath (Join-Path $project "docs") -Force | ForEach-Object {
    Copy-Item -LiteralPath $_.FullName -Destination $docsTarget -Recurse -Force
}
$licenseSource = Join-Path $project "licenses"
if (Test-Path -LiteralPath $licenseSource) {
    Copy-Item -LiteralPath $licenseSource -Destination (Join-Path $docsTarget "许可") -Recurse -Force
}
$previewSource = Join-Path $project "05_配色预览"
if (Test-Path -LiteralPath $previewSource) {
    Copy-Item -LiteralPath $previewSource -Destination (Join-Path $docsTarget "配色预览") -Recurse -Force
}
# 汇总文档（阅读入口）：合并后的单一说明文档，随交付包一起给客户
$summarySource = Join-Path $project "06_文档汇总"
if (Test-Path -LiteralPath $summarySource) {
    Copy-Item -LiteralPath $summarySource -Destination (Join-Path $docsTarget "文档汇总") -Recurse -Force
} else {
    Write-Warning "未找到 06_文档汇总（汇总文档），交付包将不含合并文档"
}
foreach ($name in @("开始阅读.txt", "版本说明.txt")) {
    if (-not (Test-Path -LiteralPath (Join-Path $target $name))) {
        Write-Warning ("交付目录缺少顶层说明文件 {0}（请手工补上）" -f $name)
    }
}

$fileCount = (Get-ChildItem -LiteralPath $target -Recurse -File).Count
$totalMb = [math]::Round(((Get-ChildItem -LiteralPath $target -Recurse -File |
    Measure-Object -Property Length -Sum).Sum / 1MB), 2)
Write-Host ("    交付目录: {0}  （{1} 个文件，{2} MB）" -f $target, $fileCount, $totalMb)

if (-not $SkipZip) {
    Write-Step "重新压缩交付 zip"
    Add-Type -AssemblyName System.IO.Compression.FileSystem
    if (Test-Path -LiteralPath $zipPath) { Remove-Item -LiteralPath $zipPath -Force }
    $staging = Join-Path $env:TEMP ("modbus-delivery-" + [guid]::NewGuid().ToString("N"))
    New-Item -ItemType Directory -Path $staging -Force | Out-Null
    Copy-Item -LiteralPath $target -Destination (Join-Path $staging $packageName) -Recurse -Force
    [System.IO.Compression.ZipFile]::CreateFromDirectory(
        $staging, $zipPath,
        [System.IO.Compression.CompressionLevel]::Optimal, $false)
    Remove-Item -LiteralPath $staging -Recurse -Force
    Write-Host ("    zip: {0}  ({1:N1} MB)" -f $zipPath, ((Get-Item $zipPath).Length / 1MB))
}

Write-Step "校验信息（请把哈希同步到 VALIDATION.md 与版本说明.txt）"
foreach ($file in @($distExe, $installer, $zipPath)) {
    if (Test-Path -LiteralPath $file) {
        Get-FileHash -LiteralPath $file -Algorithm SHA256 |
            Format-List Algorithm, Hash, Path
    }
}

Write-Step "完成"

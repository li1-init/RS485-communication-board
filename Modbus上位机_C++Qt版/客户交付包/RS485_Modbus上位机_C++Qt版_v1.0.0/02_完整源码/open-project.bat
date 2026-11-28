@echo off
cd /d "%~dp0"
set "QT_CREATOR="
if exist "D:\Qt\Tools\QtCreator\bin\qtcreator.exe" set "QT_CREATOR=D:\Qt\Tools\QtCreator\bin\qtcreator.exe"
if not defined QT_CREATOR if exist "C:\Qt\Tools\QtCreator\bin\qtcreator.exe" set "QT_CREATOR=C:\Qt\Tools\QtCreator\bin\qtcreator.exe"
if defined QT_CREATOR (
    start "" "%QT_CREATOR%" "%~dp0CMakeLists.txt"
    exit /b 0
)
echo 未找到 Qt Creator。请用任意支持 CMake 的 IDE 打开本目录的 CMakeLists.txt。
echo 如需安装：Qt 在线安装器 - Qt 6.x (MinGW 64-bit) + Qt Creator。
pause
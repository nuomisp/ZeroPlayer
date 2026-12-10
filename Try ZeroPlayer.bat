@echo off
setlocal

if not exist "%~dp0ZeroPlayer.exe" (
    echo Extract the entire ZeroPlayer Win64 package first.
    pause
    exit /b 1
)
if exist "%~dp0libmpv-2.dll" goto launch

echo ZeroPlayer needs the x64 libmpv runtime.
echo The optional download is the pinned shinchiro build 20261209 from GitHub.
echo Setup checks SHA-256 before extraction. It only installs libmpv in this folder.
choice /c YN /n /m "Download and launch ZeroPlayer? [Y/N] "
if not errorlevel 1 exit /b 1
if errorlevel 2 exit /b 0

powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0setup.ps1" -SkipBuild -DownloadLibMpv
if errorlevel 1 (
    pause
    exit /b 1
)
if not exist "%~dp0libmpv-2.dll" (
    echo libmpv-2.dll is missing. ZeroPlayer was not launched.
    pause
    exit /b 1
)

:launch
start "" /d "%~dp0." "%~dp0ZeroPlayer.exe"

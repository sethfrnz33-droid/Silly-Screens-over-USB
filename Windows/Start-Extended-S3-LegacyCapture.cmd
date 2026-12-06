@echo off
cd /d "%~dp0"
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0Start-Stream.ps1" -Extended -LegacyCapture %*
pause

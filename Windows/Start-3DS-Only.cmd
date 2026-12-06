@echo off
cd /d "%~dp0"
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0Start-Stream.ps1" -HandheldOnly -HandheldFps 60 -HandheldBudgetKbps 3000 %*
pause

@echo off
setlocal
set "REPO=https://github.com/sethfrnz33-droid/Silly-Screens-over-USB.git"
set "DEST=%~dp0..\Silly-Screens-over-USB"
if not exist "%DEST%\.git" (
  git clone "%REPO%" "%DEST%" || goto fail
)
robocopy "%~dp0." "%DEST%" /E /XD .git build managed_components /XF sdkconfig sdkconfig.old *.elf *.cia *.3dsx *.smdh *.o *.d *.map
if errorlevel 8 goto fail
cd /d "%DEST%" || goto fail
git add -A || goto fail
git diff --cached --quiet
if errorlevel 1 git commit -m "Import R53 native ESP-IDF migration candidate and R52 baseline" || goto fail
git push origin main || goto fail
echo Repository updated: %REPO%
pause
exit /b 0
:fail
echo Publish failed; review the Git output above. No force push was attempted.
pause
exit /b 1

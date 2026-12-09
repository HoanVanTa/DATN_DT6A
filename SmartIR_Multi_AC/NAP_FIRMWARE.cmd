@echo off
set "NAP_POWERSHELL="
for %%P in (pwsh.exe) do set "NAP_POWERSHELL=%%~$PATH:P"
if not defined NAP_POWERSHELL if exist "%ProgramFiles%\PowerShell\7\pwsh.exe" set "NAP_POWERSHELL=%ProgramFiles%\PowerShell\7\pwsh.exe"
if not defined NAP_POWERSHELL if exist "%USERPROFILE%\.cache\codex-runtimes\codex-primary-runtime\dependencies\native\powershell\pwsh.exe" set "NAP_POWERSHELL=%USERPROFILE%\.cache\codex-runtimes\codex-primary-runtime\dependencies\native\powershell\pwsh.exe"
if not defined NAP_POWERSHELL set "NAP_POWERSHELL=powershell.exe"
"%NAP_POWERSHELL%" -NoProfile -File "%~dp0NAP_FIRMWARE.ps1" %*
set "NAP_FIRMWARE_EXIT=%ERRORLEVEL%"
if not "%NAP_FIRMWARE_EXIT%"=="0" echo Nap firmware chua thanh cong. Xem thong bao phia tren.
pause
exit /b %NAP_FIRMWARE_EXIT%

@echo off
cd /d "%~dp0"
setlocal
set "SMARTROOM_POWERSHELL="
for %%P in (pwsh.exe) do set "SMARTROOM_POWERSHELL=%%~$PATH:P"
if not defined SMARTROOM_POWERSHELL if exist "%ProgramFiles%\PowerShell\7\pwsh.exe" set "SMARTROOM_POWERSHELL=%ProgramFiles%\PowerShell\7\pwsh.exe"
if not defined SMARTROOM_POWERSHELL if exist "%USERPROFILE%\.cache\codex-runtimes\codex-primary-runtime\dependencies\native\powershell\pwsh.exe" set "SMARTROOM_POWERSHELL=%USERPROFILE%\.cache\codex-runtimes\codex-primary-runtime\dependencies\native\powershell\pwsh.exe"
if not defined SMARTROOM_POWERSHELL set "SMARTROOM_POWERSHELL=powershell.exe"
"%SMARTROOM_POWERSHELL%" -NoProfile -ExecutionPolicy Bypass -File "%~dp0MO_CHAT_DIEN_THOAI.ps1" -Both
set "SMARTROOM_EXIT=%errorlevel%"
if not "%SMARTROOM_EXIT%"=="0" pause
exit /b %SMARTROOM_EXIT%

@echo off
cd /d "%~dp0"
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0MO_CHAT_DIEN_THOAI.ps1"
pause

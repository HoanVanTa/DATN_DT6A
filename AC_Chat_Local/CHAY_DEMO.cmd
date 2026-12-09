@echo off
cd /d "%~dp0"
python -X utf8 app.py --demo --open-browser
if errorlevel 1 pause

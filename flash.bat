@echo off
if not exist "%~dp0flash.ps1" (
  echo Please unpack the whole ZIP file first: right-click it, "Extract All".
  pause
  exit /b 1
)
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0flash.ps1" %*
pause

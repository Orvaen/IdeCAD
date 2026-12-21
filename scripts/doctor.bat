@echo off
rem Usage: doctor.bat [-Offline]

powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0doctor.ps1" %*
exit /b %errorlevel%

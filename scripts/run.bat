@echo off
rem Builds (only what changed), then launches the application.
rem Usage: run.bat [Debug^|Release] [-Jobs N] [-Rebuild]

powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0build.ps1" -Run %*
exit /b %errorlevel%

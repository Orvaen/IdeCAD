@echo off
rem Usage: build.bat [Debug^|Release] [-Jobs N] [-Rebuild] [-Clean] [-Target x64^|arm64]

powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0build.ps1" %*
exit /b %errorlevel%

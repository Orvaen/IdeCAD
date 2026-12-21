@echo off
rem Usage: setup.bat [-All] [-Tools go,python] [-Force] [-Arch x64^|arm64]

powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0setup.ps1" %*

if errorlevel 1 (
    echo [ERROR] Setup failed.
    exit /b 1
)

echo [OK] Environment ready.

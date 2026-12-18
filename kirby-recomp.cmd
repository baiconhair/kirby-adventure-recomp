@echo off
powershell.exe -NoProfile -NonInteractive -InputFormat None -ExecutionPolicy Bypass -File "%~dp0kirby-recomp.ps1" %* < NUL
exit /b %ERRORLEVEL%

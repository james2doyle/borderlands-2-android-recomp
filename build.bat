@echo off
rem Checks prerequisites, downloads the ReXGlue SDK, recompiles YOUR game\default.xex and builds.
where pwsh >nul 2>nul && (pwsh -NoProfile -ExecutionPolicy Bypass -File "%~dp0scripts\Play-Setup.ps1" %*) || (powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0scripts\Play-Setup.ps1" %*)
exit /b %ERRORLEVEL%

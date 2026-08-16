@echo off
setlocal
cd /d "%~dp0"
set "HCLR_REPO_ROOT=%~dp0"
echo HereClarity source: 0.5.0-alpha
echo Repo root: %~dp0
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0tools\Build-HereClarity.ps1" %*
set "ERR=%ERRORLEVEL%"
echo.
if not "%ERR%"=="0" echo Build failed with exit code %ERR%.
pause
exit /b %ERR%

@echo off
setlocal
set "CLI=%ProgramFiles%\Windhawk\windhawk-cli.exe"
"%CLI%" mod disable local@win11glass-dock
if errorlevel 1 (
  echo Windhawk could not disable the Dock. Run this script as administrator.
  exit /b 1
)
echo Dock disabled. If Explorer is absent, run explorer.exe from Task Manager.

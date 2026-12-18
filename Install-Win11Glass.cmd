@echo off
setlocal
set "WIN11GLASS_DIST=%~dp0"
powershell.exe -NoProfile -Command "$ErrorActionPreference='Stop'; $cli=Join-Path $env:ProgramFiles 'Windhawk\windhawk-cli.exe'; $mods=Join-Path $env:WIN11GLASS_DIST 'mods'; $reply=& $cli --json mod list | ConvertFrom-Json; if ($LASTEXITCODE -or !$reply.success) { throw 'Cannot read Windhawk mod list' }; $sources=@(Get-ChildItem -LiteralPath $mods -Filter '*.wh.cpp' -File); if (!$sources.Count) { throw 'No Win11Glass sources were found' }; foreach ($source in $sources) { $id='local@'+($source.Name -replace '\.wh\.cpp$',''); if ($id -in $reply.data.mods.id) { Write-Host ('Keeping installed mod '+$id); continue }; & $cli mod install --strict --disabled --file $source.FullName; if ($LASTEXITCODE) { throw 'Install failed. Installed modules remain disabled.' } }"
if errorlevel 1 (
  echo If Windhawk reported access denied, run this installer as administrator.
  pause
  exit /b 1
)
echo Installed modules are disabled. See README.md before enabling them.
pause

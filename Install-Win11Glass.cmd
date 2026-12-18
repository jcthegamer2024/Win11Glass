@echo off
setlocal
set "WIN11GLASS_DIST=%~dp0"
powershell.exe -NoProfile -Command "$ErrorActionPreference='Stop'; $cli=Join-Path $env:ProgramFiles 'Windhawk\windhawk-cli.exe'; $mods=Join-Path $env:WIN11GLASS_DIST 'mods'; $reply=& $cli --json mod list | ConvertFrom-Json; if ($LASTEXITCODE -or !$reply.success) { throw 'Cannot read Windhawk mod list' }; $names='dock','explorer','start-menu','notifications','window-effects'; $sources=foreach ($name in $names) { Get-Item -LiteralPath (Join-Path $mods ('win11glass-'+$name+'.wh.cpp')) }; foreach ($source in $sources) { $id='local@'+($source.Name -replace '\.wh\.cpp$',''); if ($id -in $reply.data.mods.id) { Write-Host ('Keeping installed mod '+$id); continue }; & $cli mod install $id --strict --disabled --file $source.FullName; if ($LASTEXITCODE) { throw 'Install failed. Newly installed modules remain disabled.' } }"
if errorlevel 1 (
  echo If Windhawk reported access denied, run this installer as administrator.
  pause
  exit /b 1
)
echo New modules are disabled. Existing modules were kept. See README.md before enabling them.
pause

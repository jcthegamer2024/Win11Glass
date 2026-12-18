# Recovery and backups

These commands match Windhawk 2.0 beta 1. On an installed Windhawk with a protected data store, run write commands in an elevated terminal. Read-only inspection and isolated compilation worked without elevation on the target. PowerShell script-file execution was restricted on the target and the direct CLI remained available.

## Back up and stage

From a terminal in the project:

```powershell
$cli = "$env:ProgramFiles\Windhawk\windhawk-cli.exe"
& $cli mod list
& $cli data export --mods windows-11-taskbar-styler,windows-11-file-explorer-styler --no-app-settings --offline --out .\before-win11glass.whdata
& $cli data inspect .\before-win11glass.whdata
& $cli mod install --disabled --strict --file .\mods\win11glass-dock.wh.cpp
```

Choose a new output path for each backup and keep it private. The example scope assumes both other stylers are installed. To back up Win11Glass itself before updating, include `local@win11glass-dock` or the relevant local IDs. An offline archive includes source and runtime settings. The CLI can omit a config record for default settings. Record each mod’s enabled status using `mod list`.

Disable the competing mods in Windhawk, then enable Win11Glass. The management script prints an archive path before enable, update, or uninstall operations that affect existing entries. On systems that allow local PowerShell scripts, use `-Action Status` to check known conflicts and `-Action Enable -Apply` to proceed after resolving them. `-DisableConflicts` opts into temporarily disabling detected conflicts and should be used only with explicit permission.

## Recover without the taskbar

1. Press **Ctrl+Shift+Esc** to open Task Manager. From **Run new task**, open `powershell.exe` with administrative privileges if Windhawk needs them.
2. Disable the Dock from that terminal.

   ```powershell
   & "$env:ProgramFiles\Windhawk\windhawk-cli.exe" mod disable local@win11glass-dock
   ```

3. If the shell is missing, launch `explorer.exe` from Task Manager. If Explorer is hung, restart it from Task Manager after disabling the mod.
4. Restore the prior enabled states of your existing mods in Windhawk. If you only changed the enabled state, toggling it back preserves the original settings. To restore archived source and settings, inspect the archive first and scope the import to the entries you intend to replace.

   ```powershell
   & $cli data inspect .\before-win11glass.whdata
   & $cli --yes data import .\before-win11glass.whdata --mods windows-11-taskbar-styler,windows-11-file-explorer-styler --no-app-settings --offline --on-conflict overwrite
   ```

The shipped Windhawk `command-line.txt` also documents `windhawk.exe -exit -wait` and `windhawk.exe -safe-mode`. These are fallback options if Windhawk itself must be restarted without mods. The live trial verified CLI disable and restoration of both previous stylers. It did not require switching Windhawk to safe mode.

## Isolated development without a PowerShell script

Create an empty directory under the project’s ignored `.work` folder. Save a `windhawk.ini` there with the following entries, adapting the compiler and engine paths to the installed Windhawk configuration:

```ini
[Storage]
Portable=1
CompilerPath=C:\Program Files\Windhawk\Compiler
EnginePath=C:\Program Files\Windhawk\Engine\2.0.0
AppDataPath=Data
```

Pass the directory containing this file as `--app-root`. Verify that `--app-root <directory> mod list` reports an empty store before installing any disabled source there.

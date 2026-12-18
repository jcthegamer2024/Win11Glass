# Win11Glass development

## Layout

- `mods/` contains five standalone Windhawk sources. Dock is maintained directly. The other four combine a Windhawk metadata header and an implementation from `shared/`.
- `scripts/Sync-ModSources.ps1` generates standalone sources. Use `-Check` to compare rather than write.
- `scripts/Win11Glass.ps1` provides isolated builds, a CLion compilation database and optional Windhawk management commands. The project also ships Windows command launchers and documents the direct CLI commands.
- `tests/watch-dock-log.cpp` listens for the Dock’s Windhawk debug output in the current session. Captures and local archives belong in ignored directories.
- `docs/status.md` records the target environment and verification level. `docs/recovery.md` covers recovery without Explorer.

## Build

Windhawk owns production compilation. On hosts that allow local PowerShell scripts, use:

```powershell
.\scripts\Sync-ModSources.ps1 -Check
.\scripts\Win11Glass.ps1 -Action Build -Module All
.\scripts\Win11Glass.ps1 -Action IDE -Module All
```

Build creates a fresh portable Windhawk data store under `.work`. It points to the installed compiler and engine, verifies the store starts empty, and uses `mod install --disabled --strict --file` in that store. It never runs a portable Windhawk service. The instructions in [recovery](docs/recovery.md) also cover direct CLI usage when PowerShell file execution is restricted.

Open the generated `compile_commands.json` as a compilation database project in CLion. It uses Windhawk’s `compile_flags.txt` and installed Clang. A syntax check through CLion does not replace the Windhawk link step. Keep the distributed sources self-contained. Do not add a second conventional CMake DLL build for the mods.

## Code and compatibility

Use C++23, RAII for resources where applicable, explicit process and window allowlists and narrowly scoped property changes. Use DPI-independent XAML units. Resolve capabilities at runtime and keep shell-specific class names behind explicit matches. Avoid offsets, private symbol assumptions and repeat work when the shell is idle.

The Dock and panel previews use the documented XAML diagnostic interfaces. Shell visual-tree names and diagnostic endpoint naming are Windows implementation details. Only connect within the mod’s own process. Access elements from their dispatcher thread. Preserve resource bindings and revert only properties owned by the mod. On Windows builds where the expected target or API is unavailable, keep its native styling and use Windhawk logging to investigate. Never inhibit a competing diagnostics consumer.

Explorer combines shared/explorer-chrome.inc with shared/window-frame.inc. Its WinUI 3 diagnostics connection uses Microsoft.Internal.FrameworkUdk.dll and a WinUI endpoint. The Dock uses Windows.UI.Xaml. Restrict native tree updates to folder navigation trees. Explorer and Window Effects also use supported DWM Win32 APIs. Apply a DWM setting only when its prior value can be read, so the mod can restore it. Keep file contents, control foregrounds and input semantics native.

Request approval for live experimental installs, Explorer restarts, privileged actions and system settings changes. Use the installed CLI and official archives. Never overwrite an unrelated mod configuration or touch Windows security settings. Keep the emergency CLI path available without the taskbar.

## Testing

1. Compile each selected source in a fresh portable CLI store. Check the resulting metadata and disabled flags.
2. Verify offline archive export, settings changes, removal and reimport in that store before a live install. Refuse to proceed if the native shell cannot be recovered from Task Manager.
3. For an authorized trial, record active conflicts, save an offline archive, stage the mod disabled and enable it with logging. Inspect Windhawk logs and Windows Application events. Confirm the actual shell and module versions.
4. Verify change and restoration of visible styling with authorized captures of only the relevant surface. Test native controls, keyboard navigation, high contrast, light and dark mode, mixed DPI and multiple monitors, auto-hide and fullscreen separately.
5. Sample CPU time, private memory, handles and GPU counters over repeatable workloads and idle runs. Desktop composition can be charged to DWM. An Explorer-only GPU counter cannot establish total graphics cost.
6. On disable, check property restoration and UI responsiveness. XAML can retain a diagnostics DLL mapping after the callbacks have been unadvised. Confirm a clean process launch when testing for complete DLL unload.

Do not report a runtime or visual pass from compilation alone.

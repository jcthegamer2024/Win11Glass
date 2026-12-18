# Win11Glass development

## Keep this context current

Update AGENTS.md with every project change. Record the method, design rules, verified targets and fallbacks alongside the code. Keep the detailed test history in docs/status.md. Distinguish visual checks from compilation and avoid recording personal capture contents.

## Design rules

- Dock 0.4.4 gives the shared hardware HUD a separate hudTint setting. Keep HudMaterial aligned with Quick Settings Material, using 34% tint, full brush coverage and the same luminosity curve. The taskbar retains its own HostBackdrop treatment. Verify the HUD against a contrasting pattern on screen because window-only rendering can omit compositor backdrops.

- Dock 0.4.3 intersects each native hover fill with the capsule interior in button-local coordinates. Use a Windows.UI.Composition RectangleClip one effective pixel inside the rim with separate end radii. Match BackgroundElement and BackgroundBorder only under verified button and frame ancestors. Preserve existing clips, focus, badges, input and running indicators. Test the last app and the tray chevron with pointer hover and taskbar-only captures.

- Quick Settings refraction is experimental and off the production path. Run tests/probe-refraction.cpp after OS changes. A successful Composition factory or mask does not prove that desktop pixels moved. Compare displaced stripe positions against an acrylic baseline before describing refraction. Never sample the panel recursively or use desktop capture as a rendering source. See docs/status.md for the failed 26300.10251 trial.

- Start 0.3.3 aligns the StartDropShadow and RightCompanionDropShadow borders with the glass radius in StartMenu.StartBlendedFlexFrame. Both MainContent grids are inset by one effective pixel under MainMenu or CompanionRoot. Clip them with radius minus one. Leave high-contrast borders, dismiss targets and shadow strength native. Verify all eight corners, including the outside of the glass where an old 8-pixel corner can show through. Confirmed on pale and dark test backgrounds in dark mode on build 26300.10251.

- Shell panels 0.3.2 use Windows.UI.Xaml Backdrop acrylic at full brush coverage. HostBackdrop returned a solid fallback in Start on this build. Reducing brush opacity let sharp details bleed through. Adjust tint and luminosity instead. Clear only the Quick Settings L1Grid fill. Use 38% tint for Start and 34% for Quick Settings. The separate notification and calendar surfaces retain a minimum of 85%. Never reduce parent opacity. Preserve solid fallback when advanced effects are off and keep native high contrast. Validate with a temporary colour window and panel-only captures.

- Cache the capsule interior for newly realized buttons. Do not rerun full taskbar layout from a highlight discovery callback.
- Dock 0.4.1 owns hardware indicators through Explorer's existing Windows.UI.Xaml observer. Style ConfirmatorMainGrid directly with the tray material, radius and rim. Validate the unnamed Grid under ConfirmatorFrameCanvas and HWConfirmatorUI.ConfirmatorHostControl, but never paint that wrapper. The 0.4.0 capture showed a second capsule around the native panel. Never alter indicator values, sliders, icons, timing or input. Avoid layout and media callbacks on the HUD. Require exact ancestry and restore owned properties on disable.
- A broad diagnostic Dock replacement coincided with an Explorer Windows.UI.Xaml.dll fault on build 26300.10251. Avoid general tree walks. Disable and verify unload before staging updates. Check shell PID and Application events before enabling. Preserve user settings including hideIdle. Verify each HUD separately and request approval before changing hardware settings. The 0.4.1 volume capture confirmed a single rounded surface at the native window size. Brightness and other shared indicators still need individual checks. For captures, verify the shell PID, XamlExplorerHostIslandWindow class and current HUD bounds before PrintWindow.

- Use cooler, clearer surfaces on the floating Dock and denser blue-grey tints behind text. Share the top-lit gradient rim with Quick Settings. Use one thin edge per outer surface, softer radii inside and native accent, text, focus and disabled states. Acrylic approximates glass and has no optical refraction.
- Explorer 0.4.0 sizes the selected tab clip from SelectedBackgroundPath.Data.Bounds because the layout slot can be empty. On NamespaceTreeControl, trim the native selected row during custom draw and protect long labels. Keep the DirectUI file list opaque. Tab and sidebar share selectionRadius, default 10.
- Start uses the launcher branch of shared/shell-panels.inc. Verify parent types locally before expanding targets. Keep Search opt-in and leave pinned items, recommendations, account and power actions under Windows control. Regenerate and compile both Start and Notifications after shared edits.
- On build 26300.10251 Start has two AcrylicBorder surfaces for the launcher and companion. Use 26 effective pixels, 38% tint and a 1-pixel edge. The category face is an unnamed Border directly under RootGrid in StartMenu.CategoryControl. BorderElement under StartMenu.SearchBoxToggleButton is the inline field. Guard these by hierarchy, never by measured pixel size. Keep category fills native and use a dimmer inner edge. Start 0.3.2 was visually checked in dark mode with host 10.0.26100.9818. For approved Start captures, use the taskbar Start TogglePattern and locate the visible StartMenuExperienceHost window with FindWindowEx and PID verification. PrintWindow with flag 2 isolates its surface. Foreground focus may belong to SearchHost. Never capture the full desktop as a fallback.

## Layout

- `mods/` contains five standalone Windhawk sources. Dock is maintained directly. The other four combine a Windhawk metadata header and an implementation from `shared/`.
- `scripts/Sync-ModSources.ps1` generates standalone sources. Use `-Check` to compare rather than write.
- `scripts/Win11Glass.ps1` provides isolated builds, a CLion compilation database and optional Windhawk management commands. The project also ships Windows command launchers and documents the direct CLI commands.
- `tests/watch-dock-log.cpp` listens for the Dock’s Windhawk debug output in the current session. Captures and local archives belong in ignored directories.
- `docs/status.md` records the target environment and verification level. `docs/recovery.md` covers recovery without Explorer.

## Build

Stage exactly the five named sources. Check the disabled state after compilation. Missing sources should stop builds and installs while leaving recovery usable. Disable active modules before updating them. Verify the desktop shell stays responsive across Dock replacement.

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

Before packaging a preview, check generated sources, compile all five modules, verify a full archive round trip, and test the installer twice against an isolated store. Package only the named sources, documentation, scripts and test code. Keep private archives and captures outside the zip.

Use tests/Measure-Shell.ps1 for read-only process samples where local scripts are permitted. Compare matching workloads, record the enabled modules and include DWM. Sum3DPercent sums engine counters and may exceed 100 across devices. Keep separate claims for the Dock, shared processes and the entire suite.

1. Compile each selected source in a fresh portable CLI store. Check the resulting metadata and disabled flags.
2. Verify offline archive export, settings changes, removal and reimport in that store before a live install. Refuse to proceed if the native shell cannot be recovered from Task Manager.
3. For an authorized trial, record active conflicts, save an offline archive, stage the mod disabled and enable it with logging. Inspect Windhawk logs and Windows Application events. Confirm the actual shell and module versions.
4. Verify change and restoration of visible styling with authorized captures of only the relevant surface. Test native controls, keyboard navigation, high contrast, light and dark mode, mixed DPI and multiple monitors, auto-hide and fullscreen separately.
5. Sample CPU time, private memory, handles and GPU counters over repeatable workloads and idle runs. Desktop composition can be charged to DWM. An Explorer-only GPU counter cannot establish total graphics cost.
6. On disable, check property restoration and UI responsiveness. XAML can retain a diagnostics DLL mapping after the callbacks have been unadvised. Confirm a clean process launch when testing for complete DLL unload.

Do not report a runtime or visual pass from compilation alone.

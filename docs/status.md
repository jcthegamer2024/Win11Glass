# Development status

## Target

Windows 11 Home 26H2, OS 26300.10251. The installed Explorer and DWM binaries reported 10.0.26100.8875, and Taskbar.View.dll reported 2610.27000.0.0. Windhawk 2.0.0-beta.1 is installed at `C:\Program Files\Windhawk`, with bundled Clang 20.1.3, C++/WinRT, xamlom.h and MinGW Windows headers. The separate Windows SDK was 10.0.26100.0. CLion 2026.3.2 was available.

| Component | Implemented | Verification |
| --- | --- | --- |
| Dock 0.3.1 | App capsule, separate tray and optional music player with cover art and transport controls | Compiled, enabled and visually checked on the primary taskbar at 144 DPI. |
| Explorer 0.3.3 | Inline breadcrumb path, inset search, neutral toolbar, rounded history controls, tinted sidebar and optional DWM frame settings. | Compiled, enabled and visually checked in dark mode on build 26300.10251. |
| Start and Search 0.1.0 | Guarded tinted backplates for known Start and Search visual ancestors. | Compiled in an isolated Windhawk store. Actual target names and visual result require a live trial. |
| Notifications 0.2.0 | Quick Settings and media cards, rounded tiles and optional notification centre and calendar. | Compiled and enabled. Quick Settings was visually checked in dark mode. |
| Window Effects 0.1.0 | DWM frame preferences limited to Notepad and Paint. Each app can be excluded in settings. | Compiled in an isolated Windhawk store. DWM getter support and visual result require a live trial. |

A separate Win32 test window verified that the target OS can read, set and restore DWM corner preference, system backdrop and immersive dark mode attributes. This tests API availability without loading either DWM mod into its target application.

The final isolated run compiled all five standalone files from an empty portable store, preserved a custom Dock setting through reinstall and restored the original setting and disabled state from an offline archive.

## Quick Settings and tray

The Quick Settings window showed the tinted rounded surface, reflective borders, joined split buttons, Windows accent colours and keyboard focus ring after reopening. The media region matched in diagnostics. Playback ended before the final visual check, so media card appearance remains unverified. Notification centre and calendar styling default to off. The native volume slider and toggle values were left alone.

At 144 DPI the tray and music capsule centre lines each began 15 physical pixels from the screen edge in separate captures. The tray adjustment uses a native layout margin. The music player was hidden by its idle setting during the tray test.

## Explorer 0.3.3

The Finder-inspired revision uses a common neutral surface for the current tab and both toolbar rows. The breadcrumb path sits inline, and Back, Forward and Search use soft contrast. The native file list, shortcuts and command arrangement remain under Windows control. A fresh dark-mode window at 150% scale showed the intended layout. A window kept open during the 0.3.1 and 0.3.2 previews retained an old arrow background. Reopen affected windows once. Version 0.3.3 styles the existing button grids directly.

## Earlier Explorer 0.2.3 trial

Explorer uses WinUI 3 diagnostics for the toolbar and tabs. The navigation tree uses native tree-view background messages restricted to SysTreeView32 inside NamespaceTreeControl in a CabinetWClass window. The DirectUI file view receives no styling. The field reflections are gradients. The sidebar is solid tinted and retains Windows selection highlights.

The first live pass confirmed the WinUI and tree controls. The subsequent capture of the project folder showed zero changed pixels in a 455 by 618 pixel filename region against the initial native capture. File selection remained readable. The final build handled the selected-tab repaint in a newly opened window alongside the Dock. Trial logging is off. Light theme, high contrast, mixed displays, live settings changes, network folders, search interactions and complete unload still need dedicated regression tests.

## Music player 0.3.0

The player shares the Dock diagnostics connection. A running media session supplied artwork and track details. Two taskbar captures showed the progress line advancing. Windows UI Automation exposed all three transport buttons as enabled with the Invoke pattern. Playback commands were left untested to avoid interrupting the active session. The progress estimate refreshes on playback and metadata changes and can drift after seeking. Compact layout and session loss still need runtime checks.

The user-provided Audio Visualizer & Media Controller 2.2.0 informed the compact arrangement and preference for playing sessions. The XAML controls and event-driven integration were implemented independently. [Windows media session manager](https://learn.microsoft.com/en-us/uwp/api/windows.media.control.globalsystemmediatransportcontrolssessionmanager)

## Dock 0.2.1

The full-width bar reappeared on 0.1.4. Version 0.2.1 collapses the native background control and watches for visibility resets. It filters offscreen buttons and retains the last valid capsule through transient layout changes. The full-width bar stayed hidden before, during and after adding a temporary taskbar button. The Search field was temporarily blank during the hot update and visible in the follow-up capture. File Explorer Styler was active during this check. Longer coexistence and login testing remain pending. Some underlying window details can show through Hybrid. Select Tinted or the opaque option for stronger separation.

## Earlier Dock 0.1.4 trial

An earlier implementation matched a stretching repeater and produced a wide background. The verified build measures the realized buttons and hides the validated native taskbar background while the capsule is active. The approved taskbar-only captures show distinct capsules, a visible wallpaper gap and readable controls. An inset and radius change was visible without restarting Explorer. Restoring prior settings and disabling the mod were verified through the live CLI. The previous Taskbar and File Explorer stylers were re-enabled and their taskbar appearance returned. Win11Glass Dock remains installed disabled. Explorer had no matching application crash or hang reports in the trial window. The XAML diagnostics DLL stayed mapped after disable in that process.

A hot replacement attached to the tray without restyling the app capsule in this test. A fresh Explorer session applied both. Preserve the option for an explicit Explorer restart in rollout instructions.

Native controls were visually present. This trial did not cover interaction regressions across keyboard navigation, previews, tray overflow, drag and drop, fullscreen, auto-hide, maximized windows, multiple monitors, mixed DPI, high contrast or light theme. The visible material can resolve to native Acrylic or its solid fallback. The screenshots do not establish which mode the compositor used. The project implements no optical refraction or screen capture rendering loop.

## Performance sample

One short idle sample before and after disabling the Dock used the same Explorer PID. Figures include Explorer and its other work.

| Dock | Duration | Explorer CPU time accrued | Final private memory | Final handles | Peak reported process GPU engine |
| --- | ---: | ---: | ---: | ---: | ---: |
| Enabled | 6.62 s | 0.000 s | 136.61 MiB | 3391 | 0% |
| Disabled | 6.63 s | 0.109 s | 138.60 MiB | 3117 | 0% |

These are observations from one startup state and one disable cycle. A controlled repeated sample including DWM, cold start, settings changes and repeated load/unload is still needed to isolate overhead or check for leaks.

## Remaining feature work

- Dock icon sizing and spacing controls, optional launchers and animations, and validated alternate positions.
- Explorer sidebar selection rounding, scrollbar treatment and expanded interaction testing across folder views.
- Start grid and recommended-section options, search control styling and coordinated transitions.
- Notification and Quick Settings cards, slider and toggle treatments, volume and media surfaces.
- Broader app compatibility with opt-in rules, verified DWM restoration, and performance and accessibility testing.
- Composition or Direct2D/Direct3D optical effects only if the actual host supports a suitable GPU backdrop source. The initial design uses Acrylic, which provides blur and tint. DirectComposition alone does not provide arbitrary desktop sampling. Current code does not capture the desktop.

## Technical references

- Windhawk’s beta release and shipped CLI help establish the local compile, enable/disable, backup and offline import workflow. [Windhawk releases](https://github.com/ramensoftware/windhawk/releases)
- The upstream taskbar, Start and notification implementations were consulted for candidate shell class and element names. The Win11Glass visuals, layout and state management are implemented here. [Windhawk mods repository](https://github.com/ramensoftware/windhawk-mods), [Taskbar Styler](https://github.com/ramensoftware/windhawk-mods/blob/main/mods/windows-11-taskbar-styler.wh.cpp)
- Microsoft documents the XAML diagnostics entry point and DWM attributes. Shell visual-tree names and endpoint enumeration remain implementation-dependent. [XAML diagnostics](https://learn.microsoft.com/en-us/windows/win32/api/xamlom/nf-xamlom-initializexamldiagnosticsex), [DWM attributes](https://learn.microsoft.com/en-us/windows/win32/api/dwmapi/ne-dwmapi-dwmwindowattribute), [System backdrops](https://learn.microsoft.com/en-us/windows/apps/develop/ui/system-backdrops)

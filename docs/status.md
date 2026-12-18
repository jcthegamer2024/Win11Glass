# Development status

## Target

Windows 11 Home 26H2, OS 26300.10251. The installed Explorer and DWM binaries reported 10.0.26100.8875, and Taskbar.View.dll reported 2610.27000.0.0. Windhawk 2.0.0-beta.1 is installed at `C:\Program Files\Windhawk`, with bundled Clang 20.1.3, C++/WinRT, xamlom.h and MinGW Windows headers. The separate Windows SDK was 10.0.26100.0. CLion 2026.3.2 was available.

| Component | Implemented | Verification |
| --- | --- | --- |
| Dock 0.4.3 | App capsule, rounded hover fills, separate tray, optional music player and shared hardware HUD | Compiled and enabled. End app and tray arrow highlights visually checked. Volume checked in 0.4.1. |
| Explorer 0.4.0 | Inset rounded tab and sidebar selection, inline breadcrumb path, inset search, neutral toolbar, rounded history controls, tinted sidebar and optional DWM frame settings. | Compiled, enabled and visually checked in dark mode on build 26300.10251. |
| Start and Search 0.3.3 | Rounded Start and companion panels, category cards, inline search and optional standalone Search. | Compiled and enabled. Start visually checked in dark mode. Separate Search styling off and unverified. |
| Notifications 0.3.2 | Quick Settings and media cards, rounded tiles and optional notification centre and calendar. | Compiled and enabled. Quick Settings was visually checked in dark mode. |
| Window Effects 0.1.0 | DWM frame preferences limited to Notepad and Paint. Each app can be excluded in settings. | Compiled in an isolated Windhawk store. DWM getter support and visual result require a live trial. |

A separate Win32 test window verified that the target OS can read, set and restore DWM corner preference, system backdrop and immersive dark mode attributes. This tests API availability without loading either DWM mod into its target application.

The final isolated run compiled all five standalone files from an empty portable store, preserved a custom Dock setting through reinstall and restored the original setting and disabled state from an offline archive.

## Dock 0.4.3 preview checks

The last app and tray chevron retained visible highlights inside the rim in taskbar captures. The running indicator remained visible. The primary desktop Explorer PID stayed unchanged during the staged update. There were no matching application crash or hang events in the test interval. All five sources compiled in a clean store and all five were restored disabled after archive export, removal and reimport. The installer ran twice against a separate portable store and skipped existing modules on its second run.

Short desktop samples on 12 logical processors compared Dock disabled with Dock 0.4.3 enabled. Other modules remained active. Each sample included eight GPU readings at two-second intervals. CPU is a percentage of machine capacity. GPU is the sum of per-process 3D engine percentages. Private memory is the end value for desktop Explorer.

| Dock | Seconds | Explorer CPU | Explorer 3D | Private MiB | Handle change | DWM CPU | DWM 3D |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Disabled | 18.0 | 0.138% | 0.063% | 283.4 | +14 | 0.919% | 12.38% |
| Enabled | 17.9 | 0.036% | 0.023% | 280.7 | +8 | 0.873% | 16.69% |
| Enabled again | 17.8 | 0.124% | 0.033% | 280.7 | -9 | 0.797% | 15.24% |

The shared Explorer process showed low activity in both states. DWM 3D readings were higher with the Dock active. Desktop activity was uncontrolled, and retained DLLs, the rest of the suite and other windows contribute to measurements. A longer controlled GPU comparison, leak testing, mixed DPI, accessibility, fullscreen and other Windows builds remain release checks. Window Effects still needs a live trial.

## Hardware HUD 0.4.1

The volume island in Explorer reuses ConfirmatorMainGrid. The outer wrapper produced a double border in 0.4.0. Targeting the inner grid restored the 234 by 62 host size and gave a single rounded capsule with native percentage, slider and icon. The test returned the volume from 60% to 62%. Brightness, other indicators, light mode, high contrast and live switch restoration remain unverified.

During the preliminary diagnostic Dock replacement, Explorer crashed in Windows.UI.Xaml.dll (0xc000027b) and Windows restarted it. Cause unresolved. Disabling the probe left the DLL mapped. After staging disabled and restarting the desktop shell once, the taskbar, tray and HUD matched. The subsequent 0.4.1 update used a separate disable interval and responsiveness checks. No further Explorer crash events were seen during the trial. Old DLL mappings can persist. Preserve the archive and use the recovery instructions before updates.

## Start corners 0.3.3

The native Start and companion shadows retained 8-pixel rounding behind the 26-pixel acrylic. Match their radii to the panel and inset the content radius by one effective pixel. All eight corners were visually checked in dark mode against pale and dark backgrounds. The previous extra edge was absent. Light mode and other scale factors remain unverified.

## Translucent panels 0.3.2

Start and Quick Settings use acrylic with 38% and 34% tint respectively. On this build HostBackdrop produced a flat fallback in Start. The next trial used partial brush opacity and showed sharp shapes through the blur. Full brush coverage with a lighter tint softened the test window colours while retaining native text and icons. Verified on both panels in dark mode. Windhawk compiled and reimported each module in an isolated store. Light mode, high contrast, notification centre, media and standalone Search were not visually checked in this trial.

## Start 0.2.0

On build 26300.10251, host 10.0.26100.9818 accepted both acrylic panels. A dark-mode capture confirmed the rounded launcher, companion, category edges and inset search field. No matching Start or Search crash or hang events appeared in the trial window. Disabled-store archive reimport restored radius 26 after a change to 12. Live disable restoration, pin hover, keyboard interaction, accessibility modes, light appearance, mixed DPI and performance remain unchecked. SearchHost is included for the optional panel and can attach diagnostics even when its styling is off.

## Quick Settings and tray

### Refraction experiment on build 26300.10251

Run the standalone capability check from the project root with the installed Windhawk compiler. It creates no shell hooks and does not capture the screen.

```powershell
& "$env:ProgramFiles\Windhawk\Compiler\bin\clang++.exe" --target=x86_64-w64-mingw32 -std=c++23 -fms-extensions -static tests\probe-refraction.cpp -o .work\probe-refraction.exe -lruntimeobject -lole32 -loleaut32 -lcoremessaging
& .\.work\probe-refraction.exe
```

Windows.UI.Composition accepted an affine effect with an ordinary surface. Binding a backdrop to that effect failed with 0x80070057. The displacement map factory also returned 0x80070057 for an unsupported effect type. The [Composition effect list](https://learn.microsoft.com/en-us/windows/apps/develop/composition/composition-effects) and [graphics effect interop declarations](https://github.com/microsoft/win32metadata/blob/main/generation/WinSDK/RecompiledIdlHeaders/winrt/windows.graphics.effects.interop.h) document the interfaces used by the probe.

The temporary live test placed a separate acrylic plate behind the controls in ControlCenterRegion. A CompositionVisualSurface referenced only that plate. Two gradient masks blended a centred 1.22x sample into the outer 52 effective pixels. The 358 by 333 surface attached but mainly darkened the edges. At row 6 of the panel crop the mean x positions of the ten strongest cyan pixels in each stripe were 84.5 and 243.8 before, 84.2 and 242.2 during, and 84.5 and 243.8 after restoration. This did not demonstrate useful refraction. The test build was removed and the original 0.3.2 archive restored with tint 34 and logging off. Keep the captures local because the panel contains network details.

The Quick Settings window showed the tinted rounded surface, reflective borders, joined split buttons, Windows accent colours and keyboard focus ring after reopening. The media region matched in diagnostics. Playback ended before the final visual check, so media card appearance remains unverified. Notification centre and calendar styling default to off. The native volume slider and toggle values were left alone.

At 144 DPI the tray and music capsule centre lines each began 15 physical pixels from the screen edge in separate captures. The tray adjustment uses a native layout margin. The music player was hidden by its idle setting during the tray test.

## Explorer 0.4.0

The active tab uses a rounded composition clip sized from the selected path geometry. The sidebar trims the native highlight during custom draw and lets the trailing edge extend to the viewport for long labels. The shared selectionRadius setting defaults to 10 effective pixels. Both shapes were observed in a dark project folder on build 26300.10251. Light mode, mixed DPI, RTL and rapid tab changes still need testing. The breadcrumb path sits inline, and Back, Forward and Search use soft contrast. The native file list, shortcuts and command arrangement remain under Windows control. A fresh dark-mode window at 150% scale showed the intended layout. A window kept open during the 0.3.1 and 0.3.2 previews retained an old arrow background. Reopen affected windows once. Version 0.3.3 styles the existing button grids directly.

## Earlier Explorer 0.2.3 trial

Explorer uses WinUI 3 diagnostics for the toolbar and tabs. The navigation tree uses native tree-view background messages restricted to SysTreeView32 inside NamespaceTreeControl in a CabinetWClass window. The DirectUI file view receives no styling. The field reflections are gradients. The sidebar is solid tinted and retains Windows selection highlights.

The first live pass confirmed the WinUI and tree controls. The subsequent capture of the project folder showed zero changed pixels in a 455 by 618 pixel filename region against the initial native capture. File selection remained readable. The final build handled the selected-tab repaint in a newly opened window alongside the Dock. Trial logging is off. Light theme, high contrast, mixed displays, live settings changes, network folders, search interactions and complete unload still need dedicated regression tests.

## Music player 0.3.0

The player shares the Dock diagnostics connection. A running media session supplied artwork and track details. Two taskbar captures showed the progress line advancing. Windows UI Automation exposed all three transport buttons as enabled with the Invoke pattern. Playback commands were left untested to avoid interrupting the active session. The progress estimate refreshes on playback and metadata changes and can drift after seeking. Compact layout and session loss still need runtime checks.

The user-provided Audio Visualizer & Media Controller 2.2.0 informed the compact arrangement and preference for playing sessions. The XAML controls and event-driven integration were implemented independently. [Windows media session manager](https://learn.microsoft.com/en-us/uwp/api/windows.media.control.globalsystemmediatransportcontrolssessionmanager)

## Dock 0.2.1

The full-width bar reappeared on 0.1.4. Version 0.2.1 collapses the native background control and watches for visibility resets. It filters offscreen buttons and retains the last valid capsule through transient layout changes. The full-width bar stayed hidden before, during and after adding a temporary taskbar button. The Search field was temporarily blank during the hot update and visible in the follow-up capture. File Explorer Styler was active during this check. Longer coexistence and login testing remain pending. Some underlying window details can show through Hybrid. Select Tinted or the opaque option for stronger separation.

## Earlier Dock 0.1.4 trial

An earlier implementation matched a stretching repeater and produced a wide background. The verified build measures the realized buttons and hides the validated native taskbar background while the capsule is active. The approved taskbar-only captures show distinct capsules, a visible wallpaper gap and readable controls. An inset and radius change was visible without restarting Explorer. Restoring prior settings and disabling the mod were verified through the live CLI. The previous Taskbar and File Explorer stylers were re-enabled and their taskbar appearance returned. That earlier trial ended with Dock disabled. Explorer had no matching application crash or hang reports in the trial window. The XAML diagnostics DLL stayed mapped after disable in that process.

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
- Explorer scrollbar treatment and expanded interaction testing across folder views.
- Start grid and recommended-section options, standalone Search verification and coordinated transitions.
- Notification and Quick Settings cards, slider and toggle treatments, volume and media surfaces.
- Broader app compatibility with opt-in rules, verified DWM restoration, and performance and accessibility testing.
- Composition or Direct2D/Direct3D optical effects only if the actual host supports a suitable GPU backdrop source. The initial design uses Acrylic, which provides blur and tint. DirectComposition alone does not provide arbitrary desktop sampling. Current code does not capture the desktop.

## Technical references

- Windhawk’s beta release and shipped CLI help establish the local compile, enable/disable, backup and offline import workflow. [Windhawk releases](https://github.com/ramensoftware/windhawk/releases)
- The upstream taskbar, Start and notification implementations were consulted for candidate shell class and element names. The Win11Glass visuals, layout and state management are implemented here. [Windhawk mods repository](https://github.com/ramensoftware/windhawk-mods), [Taskbar Styler](https://github.com/ramensoftware/windhawk-mods/blob/main/mods/windows-11-taskbar-styler.wh.cpp)
- Microsoft documents the XAML diagnostics entry point and DWM attributes. Shell visual-tree names and endpoint enumeration remain implementation-dependent. [XAML diagnostics](https://learn.microsoft.com/en-us/windows/win32/api/xamlom/nf-xamlom-initializexamldiagnosticsex), [DWM attributes](https://learn.microsoft.com/en-us/windows/win32/api/dwmapi/ne-dwmapi-dwmwindowattribute), [System backdrops](https://learn.microsoft.com/en-us/windows/apps/develop/ui/system-backdrops)

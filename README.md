# Win11Glass

Win11Glass is an experimental native C++ Windhawk suite for Windows 11. The Dock adds two rounded glass surfaces to the Windows taskbar: a capsule sized to the visible buttons and a separate capsule for the system tray. Windows continues to handle pinning, app switching, previews, jump lists, system icons and flyouts. The implementation follows the existing taskbar alignment and work area.

The Dock was tested on Windows 11 Home 26H2 build 26300.10251 with Windhawk 2.0 beta 1. Explorer, Start and Quick Settings were also tested on this build. Standalone Search styling and Window Effects remain previews. See [development status](docs/status.md) for feature coverage.

## Install

This build is a public preview for Windows 11 x64. Back up existing Windhawk settings first. Keep [Disable-Dock.cmd](Disable-Dock.cmd) and [recovery instructions](docs/recovery.md) available outside Explorer. A previous experimental Dock update coincided with an Explorer crash. Install with the modules disabled and enable them individually.

1. Install Windhawk 2.0 beta 1 or a compatible version with the local-source CLI.
2. Run [Install-Win11Glass.cmd](Install-Win11Glass.cmd) to stage all five modules disabled. On a protected Windhawk installation, run the launcher as administrator.
3. In Windhawk, disable the Windows 11 Taskbar Styler and File Explorer Styler before enabling Win11Glass Dock. Both can occupy Explorer’s XAML diagnostics session. Back up your settings first. [Recovery and backups](docs/recovery.md)
4. Enable **Win11Glass Dock**. If the tray changes and the dock does not appear after a hot update, restart Explorer after saving work in open File Explorer windows.

For an individual disabled install, pass its file to the official CLI:

```powershell
$cli = "$env:ProgramFiles\Windhawk\windhawk-cli.exe"
& $cli mod install --disabled --strict --file .\mods\win11glass-dock.wh.cpp
```

Dock 0.4.3 keeps native app and tray hover highlights within the rounded glass. **Glass hardware HUD** styles volume, brightness and other indicators that use the same Windows panel. It follows the tray material, tint, radius, edge and opaque mode settings. Turn off that switch to keep the native HUD. Volume was visually verified. Other indicators depend on the hardware and Windows build.

For File Explorer, disable Windows 11 File Explorer Styler and enable **Win11Glass Explorer**. The Dock and Explorer can run together. Disable Windows 11 Start Menu Styler before enabling **Win11Glass Start and Search**. For Quick Settings, disable Windows 11 Notification Center Styler and enable **Win11Glass Notifications**. Use one styler per affected surface.

## Settings

The **music player** sits in its own capsule on the left. It follows Windows media sessions, prefers active playback and shows artwork, title, artist and a playback progress line when available. Previous, play/pause and next depend on the app's supported controls. The progress line is display-only. With limited space the player switches to controls only, then hides.

Open **Win11Glass Dock → Settings** to turn off **Show music player** or enable **Hide player when no media session is available**. Paused sessions keep their playback controls.

Open **Settings** on the relevant Windhawk mod. The Dock offers Hybrid, Clear and Tinted materials, a tint override, capsule radius, vertical inset, edge highlight, separate tray styling and an opaque option. These settings apply live when the shell dispatcher is available. Windows provides the native taskbar alignment, icon sizes, automatic appearance, animations, auto-hide and monitor behaviour.

Dock material uses Windows Acrylic with a solid fallback. The effect depends on the host and Windows transparency policy. The captured trial verified capsule geometry and readable controls. Optical refraction, custom animation, icon magnification and a Recycle Bin launcher remain future work.

Explorer styles the selected tab, address and search fields, toolbar and navigation tree. The address breadcrumbs sit directly on a neutral toolbar. Search and the history controls have subtle inset backgrounds. The active tab and sidebar selection share a corner radius of 10 by default. Adjust it from 4 to 14 in Windhawk or disable either treatment separately. Search has its own roundness and contrast settings. File content stays opaque. Optional DWM frame settings are separate from the control styling. Window Effects only targets Notepad and Paint by default. Start uses tinted acrylic, a reflective edge, rounded category cards and a lighter search field. Adjust the radius and tint in Windhawk or choose an opaque surface. Styling the separate Windows Search panel is opt-in.

For more background colour, lower **Glass tint** in Windhawk. Start defaults to 38% and Quick Settings to 34%. Raise the tint for stronger contrast. Both use Windows acrylic blur and support a solid background. Windows can substitute a solid colour when transparency is unavailable.

In **Win11Glass Notifications**, Quick Settings and media styling are enabled by default. Adjust the panel radius, tint and tile rounding there. Notification centre and calendar styling are opt-in. The Dock reserves 10 effective pixels at the screen edges for the tray and music player.

## Update and remove

Running the installer again keeps existing modules. To update, back up the installed mod, disable it and wait for the shell to settle. Use the individual CLI command above with the new source. Review the module and re-enable it in Windhawk. Disable or uninstall modules individually from Windhawk. [Recovery and backups](docs/recovery.md)

[How to build and test](AGENTS.md) · [Current status](docs/status.md)

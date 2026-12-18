# Win11Glass

Win11Glass is an experimental native C++ Windhawk suite for Windows 11. The Dock adds two rounded glass surfaces to the Windows taskbar: a capsule sized to the visible buttons and a separate capsule for the system tray. Windows continues to handle pinning, app switching, previews, jump lists, system icons and flyouts. The implementation follows the existing taskbar alignment and work area.

The Dock was tested on Windows 11 Home 26H2 build 26300.10251 with Windhawk 2.0 beta 1. Explorer and Quick Settings were also tested on this build. Start and Search and Window Effects are compile-tested previews. See [development status](docs/status.md) for feature coverage.

## Install

1. Install Windhawk 2.0 beta 1 or a compatible version with the local-source CLI.
2. Run [Install-Win11Glass.cmd](Install-Win11Glass.cmd) to stage all five modules disabled. On a protected Windhawk installation, run the launcher as administrator.
3. In Windhawk, disable the Windows 11 Taskbar Styler and File Explorer Styler before enabling Win11Glass Dock. Both can occupy Explorer’s XAML diagnostics session. Back up your settings first. [Recovery and backups](docs/recovery.md)
4. Enable **Win11Glass Dock**. If the tray changes and the dock does not appear after a hot update, restart Explorer after saving work in open File Explorer windows.

For an individual disabled install, pass its file to the official CLI:

```powershell
$cli = "$env:ProgramFiles\Windhawk\windhawk-cli.exe"
& $cli mod install --disabled --strict --file .\mods\win11glass-dock.wh.cpp
```

For File Explorer, disable Windows 11 File Explorer Styler and enable **Win11Glass Explorer**. The Dock and Explorer can run together. The Start and Search preview conflicts with Windows 11 Start Menu Styler. For Quick Settings, disable Windows 11 Notification Center Styler and enable **Win11Glass Notifications**. Use one styler per affected surface.

## Settings

The **music player** sits in its own capsule on the left. It follows Windows media sessions, prefers active playback and shows artwork, title, artist and a playback progress line when available. Previous, play/pause and next depend on the app's supported controls. The progress line is display-only. With limited space the player switches to controls only, then hides.

Open **Win11Glass Dock → Settings** to turn off **Show music player** or enable **Hide player when no media session is available**. Paused sessions keep their playback controls.

Open **Settings** on the relevant Windhawk mod. The Dock offers Hybrid, Clear and Tinted materials, a tint override, capsule radius, vertical inset, edge highlight, separate tray styling and an opaque option. These settings apply live when the shell dispatcher is available. Windows provides the native taskbar alignment, icon sizes, automatic appearance, animations, auto-hide and monitor behaviour.

Dock material uses Windows Acrylic with a solid fallback. The effect depends on the host and Windows transparency policy. The captured trial verified capsule geometry and readable controls. Optical refraction, custom animation, icon magnification and a Recycle Bin launcher remain future work.

Explorer styles the selected tab, address and search fields, toolbar and navigation tree. The address breadcrumbs sit directly on a neutral toolbar. Search and the history controls have subtle inset backgrounds. Settings includes separate switches for the toolbar, navigation fields, tabs and sidebar, plus search roundness and contrast. File content stays opaque. Optional DWM frame settings are separate from the control styling. Window Effects only targets Notepad and Paint by default. The Start and Search preview targets selected background panels.

In **Win11Glass Notifications**, Quick Settings and media styling are enabled by default. Adjust the panel radius, tint and tile rounding there. Notification centre and calendar styling are opt-in. The Dock reserves 10 effective pixels at the screen edges for the tray and music player.

## Update and remove

Update from an elevated terminal by backing up the installed local mod and installing the newer source with `--disabled`. Review the new module and re-enable it in Windhawk. Disable or uninstall modules individually from Windhawk. [Recovery and backups](docs/recovery.md)

[How to build and test](AGENTS.md) · [Current status](docs/status.md)

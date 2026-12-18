[CmdletBinding()]
param(
    [ValidateSet('Status','Build','IDE','Install','Update','Enable','Disable','Uninstall','Restore')]
    [string]$Action = 'Status',
    [ValidateSet('All','Dock','Explorer','StartMenu','Notifications','WindowEffects')]
    [string]$Module = 'Dock',
    [string]$WindhawkRoot = "$env:ProgramFiles\Windhawk",
    [string]$Archive,
    [switch]$Apply,
    [switch]$DisableConflicts
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$project = Split-Path -Parent $PSScriptRoot
$cli = Join-Path $WindhawkRoot 'windhawk-cli.exe'
if (!(Test-Path -LiteralPath $cli -PathType Leaf)) { throw "Windhawk CLI missing at $cli" }

$names = [ordered]@{
    Dock = 'win11glass-dock'
    Explorer = 'win11glass-explorer'
    StartMenu = 'win11glass-start-menu'
    Notifications = 'win11glass-notifications'
    WindowEffects = 'win11glass-window-effects'
}
$conflicts = @{
    Dock = @('windows-11-taskbar-styler','windows-11-file-explorer-styler',
             'taskbar-vertical','taskbar-multi-tray','taskbar-icon-size')
    Explorer = @('windows-11-file-explorer-styler')
    StartMenu = @('windows-11-start-menu-styler')
    Notifications = @('windows-11-notification-center-styler')
    WindowEffects = @()
}
$chosen = if ($Module -eq 'All') { @($names.Keys) } else { @($Module) }
$components = @(foreach ($name in $chosen) {
    $file = Join-Path $project "mods\$($names[$name]).wh.cpp"
    if (Test-Path -LiteralPath $file -PathType Leaf) {
        [pscustomobject]@{ Name = $name; Id = "local@$($names[$name])"; File = $file }
    } elseif ($Action -in 'Install','Build','Update','IDE') {
        throw "Missing module source $file"
    } else {
        # Recovery must work even if the source files are missing.
        [pscustomobject]@{ Name = $name; Id = "local@$($names[$name])"; File = $file }
    }
})
if (!$components.Count) { throw 'No sources selected.' }

$work = Join-Path $project '.work'
$root = $WindhawkRoot
function Invoke-Windhawk {
    $output = & $cli --app-root $root @args
    if ($LASTEXITCODE -ne 0) { throw "Windhawk failed ($LASTEXITCODE) for $($args -join ' ')" }
    $output
}
function Read-Mods {
    $result = Invoke-Windhawk --json mod list | ConvertFrom-Json
    if (!$result.success) { throw 'Windhawk did not return installed mods.' }
    $result.data.mods
}
function Export-Mods([string[]]$Ids) {
    if (!$Ids.Count) { return }
    $folder = Join-Path $work 'backups'
    New-Item -ItemType Directory -Path $folder -Force | Out-Null
    $file = Join-Path $folder ("windhawk-{0}.whdata" -f [guid]::NewGuid())
    Invoke-Windhawk data export --no-app-settings --offline --mods ($Ids -join ',') --out $file | Out-Host
    $manifest = (Invoke-Windhawk --json data inspect $file | ConvertFrom-Json).data.manifest
    foreach ($id in $Ids) {
        $entry = @($manifest.mods | Where-Object modId -eq $id)
        if ($entry.Count -ne 1 -or !$entry[0].hasSource -or !$entry[0].hasSettings ) {
            throw "Incomplete offline backup for $id. Windhawk configuration has not changed."
        }
    }
    Write-Host "Offline backup $file"
}
function Get-Conflicts($Installed, $Selected) {
    $known = @(foreach ($item in $Selected) { $conflicts[$item.Name] })
    @($Installed | Where-Object {
        $_.enabled -and (($_.id -replace '^(local|external)@','') -in $known)
    })
}

if ($Action -eq 'IDE') {
    $line = @(Get-Content -LiteralPath (Join-Path $WindhawkRoot 'windhawk.ini') |
        Where-Object { $_ -match '^CompilerPath=' })
    if ($line.Count -ne 1) { throw 'Cannot resolve the installed Windhawk compiler.' }
    $compiler = [Environment]::ExpandEnvironmentVariables(($line[0] -split '=',2)[1].Trim())
    if (![IO.Path]::IsPathRooted($compiler)) { $compiler = Join-Path $WindhawkRoot $compiler }
    $clang = (Resolve-Path -LiteralPath (Join-Path $compiler 'bin\clang++.exe')).Path
    $flags = [IO.File]::ReadAllLines((Join-Path $compiler 'compile_flags.txt')) | Where-Object { $_ }
    $database = @(foreach ($item in $components) {
        [pscustomobject]@{ directory = $project; file = $item.File;
            arguments = @($clang) + $flags + @('-fsyntax-only', $item.File) }
    })
    ConvertTo-Json -InputObject $database -Depth 5 |
        Set-Content -Encoding UTF8 -LiteralPath (Join-Path $project 'compile_commands.json')
    Write-Host 'Open compile_commands.json as a project in CLion.'
    return
}
if ($Action -eq 'Build') {
    $root = Join-Path $work ("build-{0}" -f [guid]::NewGuid())
    New-Item -ItemType Directory -Path $root -Force | Out-Null
    $storage = Get-Content -LiteralPath (Join-Path $WindhawkRoot 'windhawk.ini')
    $compilerEntry = @($storage | Where-Object { $_ -match '^CompilerPath=' })
    $engineEntry = @($storage | Where-Object { $_ -match '^EnginePath=' })
    if ($compilerEntry.Count -ne 1 -or $engineEntry.Count -ne 1) { throw 'Cannot resolve the installed Windhawk toolchain.' }
    function Resolve-InstallPath([string]$Entry) {
        $path = [Environment]::ExpandEnvironmentVariables(($Entry -split '=',2)[1].Trim())
        if (![IO.Path]::IsPathRooted($path)) { $path = Join-Path $WindhawkRoot $path }
        (Resolve-Path -LiteralPath $path).Path
    }
    $compiler = Resolve-InstallPath $compilerEntry[0]
    $engine = Resolve-InstallPath $engineEntry[0]
    @('[Storage]','Portable=1',"CompilerPath=$compiler","EnginePath=$engine",'AppDataPath=Data') |
        Set-Content -Encoding Ascii -LiteralPath (Join-Path $root 'windhawk.ini')
    if (@(Read-Mods).Count) { throw 'Isolated Windhawk store must be empty.' }
    foreach ($item in $components) {
        Invoke-Windhawk mod install $item.Id --disabled --strict --file $item.File
    }
    $built = @(Read-Mods)
    foreach ($item in $components) {
        $match = @($built | Where-Object { $_.id -eq $item.Id })
        if ($match.Count -ne 1 -or $match[0].enabled -or !$match[0].config.disabled) {
            throw "Unexpected build state for $($item.Id)"
        }
    }
    Write-Host "Isolated build $root"
    return
}

$installed = @(Read-Mods)
$selectedIds = @($components.Id)
$existing = @($installed | Where-Object { $_.id -in $selectedIds })
$clash = @(Get-Conflicts $installed $components)
if ($Action -eq 'Status') {
    [pscustomobject]@{ Selected = $selectedIds; Installed = @($existing | Select-Object id,version,enabled);
                       EnabledConflicts = @($clash | Select-Object id,version) } | ConvertTo-Json -Depth 4
    return
}
if (!$Apply) { throw 'Pass -Apply to authorize changes to the selected Windhawk configuration.' }

switch ($Action) {
    Install {
        foreach ($item in $components) {
            if ($item.Id -in @($existing | ForEach-Object id)) {
                Write-Host "Keeping installed mod $($item.Id)"
                continue
            }
            Invoke-Windhawk mod install $item.Id --disabled --strict --file $item.File
        }
    }
    Update {
        if (!$existing.Count) { throw 'No selected modules are installed.' }
        Export-Mods @($existing.Id)
        foreach ($item in $components | Where-Object { $_.Id -in $existing.Id }) {
            if ($item.Id -in @($existing | Where-Object enabled | ForEach-Object id)) {
                Invoke-Windhawk mod disable $item.Id
                if ($item.Name -eq 'Dock') {
                    Start-Sleep -Seconds 6
                    if (@(Get-Process explorer -ErrorAction SilentlyContinue | Where-Object Responding).Count -eq 0) {
                        throw 'Explorer unavailable after disabling Dock. Check docs/recovery.md before continuing.'
                    }
                }
            }
            Invoke-Windhawk mod install $item.Id --disabled --strict --file $item.File
        }
        Write-Host 'Updated modules are disabled. Run Enable after reviewing conflicts.'
    }
    Enable {
        if ($existing.Count -ne $components.Count) { throw 'Install the selected modules before enabling them.' }
        if ($clash.Count -and !$DisableConflicts) {
            throw "Enabled conflicts: $($clash.id -join ', '). Disable them first or explicitly pass -DisableConflicts."
        }
        $affected = @($existing) + @($clash)
        Export-Mods @($affected.Id)
        $disabled = @()
        $enabled = @()
        try {
            foreach ($item in $clash) {
                Invoke-Windhawk mod disable $item.id
                $disabled += $item.id
            }
            foreach ($item in $existing | Where-Object { !$_.enabled }) {
                Invoke-Windhawk mod enable $item.id
                $enabled += $item.id
            }
        } catch {
            foreach ($id in $enabled) {
                try { Invoke-Windhawk mod disable $id } catch { Write-Warning "Could not disable $id." }
            }
            foreach ($id in $disabled) {
                try { Invoke-Windhawk mod enable $id } catch { Write-Warning "Could not restore $id." }
            }
            throw
        }
    }
    Disable {
        foreach ($item in $existing) { Invoke-Windhawk mod disable $item.id }
    }
    Uninstall {
        if (!$existing.Count) { return }
        Export-Mods @($existing.Id)
        foreach ($item in $existing) { Invoke-Windhawk --yes mod remove $item.id }
    }
    Restore {
        if (!$Archive) { throw 'Supply the exact -Archive path printed by the previous operation.' }
        $path = (Resolve-Path -LiteralPath $Archive).Path
        $manifest = (Invoke-Windhawk --json data inspect $path | ConvertFrom-Json).data.manifest
        $related = @($selectedIds) + @(foreach ($name in $chosen) { $conflicts[$name] })
        $allowed = @($manifest.mods | Where-Object { ($_.modId -in $related) -or
            (($_.modId -replace '^(local|external)@','') -in $related) })
        if (!$allowed.Count) { throw 'This archive contains no selected module or corresponding conflict.' }
        foreach ($item in $allowed) {
            if (!$item.hasSource -or !$item.hasSettings ) {
                throw "Archive entry $($item.modId) is missing source or settings."
            }
        }
        $restoreIds = @($allowed.modId)
        $replaced = @($installed | Where-Object { $_.id -in $restoreIds })
        if ($replaced.Count) { Export-Mods @($replaced.Id) }
        Invoke-Windhawk --yes data import $path --mods ($restoreIds -join ',') --no-app-settings --offline --on-conflict overwrite
    }
}

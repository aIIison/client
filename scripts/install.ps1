# Installs P2SR Client into its own folder and adds the shortcuts that start
# it: on Windows one on the desktop and, in the Start menu, the client, its
# safe mode (every mod off) and its uninstaller; on Linux the applications
# menu entries (install.sh writes them). The client finds Portal 2 through
# Steam and starts it itself, so nothing is written to the game folder or to
# Steam, and Portal 2's own Steam entry stays as it was. It installs from the
# release package it sits in (run Install.cmd, or this script, from the
# extracted package), or from a build in the repository (scripts/build.ps1).
# Most players run the setup instead (scripts/setup.iss), which installs the
# same way.
# Running it again updates the client in place; the user data folder is never
# touched. -Uninstall removes the shortcuts and the client folder. Works in
# Windows PowerShell 5.1 and PowerShell 7.
param(
    [string]$Destination = '',
    [ValidateSet('Release','Debug')][string]$Configuration = 'Release',
    # a build folder or an extracted package; by default the package this
    # script sits in, else the repository's build.
    [string]$BuildDirectory = '',
    # no shortcuts (test installs, scripts/game_test.ps1 -Installed).
    [switch]$NoShortcuts,
    # where the shortcuts go instead of the desktop and the Start menu's
    # "P2SR Client" folder (on Linux, the applications folder), for tests.
    [string]$DesktopFolder = '',
    [string]$MenuFolder = '',
    # keep the player's own files in mods/ and triggers/ when updating; always
    # so on Linux, where the client folder is also the data folder (tests).
    [switch]$KeepPlayerFiles,
    # remove the shortcuts and the client folder; the user data stays.
    [switch]$Uninstall
)
$ErrorActionPreference = 'Stop'

$boot = if ($IsLinux) { 'p2sr' } else { 'p2sr.exe' }
$core = if ($IsLinux) { 'p2sr_core.so' } else { 'p2sr_core.dll' }
$splash = if ($IsLinux) { 'p2sr_splash' } else { 'p2sr_splash.exe' }
$appName = 'P2SR Client'
if (-not $IsLinux) {
    if (-not $DesktopFolder) { $DesktopFolder = [Environment]::GetFolderPath('Desktop') }
    if (-not $MenuFolder) { $MenuFolder = Join-Path ([Environment]::GetFolderPath('Programs')) $appName }
}

# Linux: install.sh in the client folder writes or removes the menu entries.
function Invoke-LinuxEntries([string]$Folder, [string[]]$Arguments) {
    $script = Join-Path $Folder 'install.sh'
    if (-not (Test-Path -LiteralPath $script)) { throw "install.sh was not found in $Folder." }
    $previous = $env:P2SR_APPLICATIONS
    if ($MenuFolder) { $env:P2SR_APPLICATIONS = $MenuFolder }
    try {
        & sh $script @Arguments
        if ($LASTEXITCODE -ne 0) { throw "install.sh failed with $LASTEXITCODE." }
    } finally {
        $env:P2SR_APPLICATIONS = $previous
    }
}

# gives a shortcut the running game's app ID (src/os/taskbar_windows.cpp), so that on the taskbar the two are one button.
function Set-AppId([string]$Path) {
    if (-not ('P2srShortcut' -as [type])) {
        Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;

public static class P2srShortcut {
    [StructLayout(LayoutKind.Sequential, Pack = 4)] struct Key { public Guid Format; public int Id; }

    // PROPVARIANT, 16 bytes in a 32-bit process and 24 in a 64-bit one.
    [StructLayout(LayoutKind.Sequential)] struct Value { public short Type, A, B, C; public IntPtr Text, D; }

    [ComImport, Guid("886D8EEB-8CF2-4446-8D02-CDBA1DBDCF99"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    interface IPropertyStore {
        void GetCount(out int count);
        void GetAt(int index, out Key key);
        void GetValue(ref Key key, out Value value);
        void SetValue(ref Key key, ref Value value);
        void Commit();
    }

    [DllImport("shell32.dll", CharSet = CharSet.Unicode, PreserveSig = false)]
    static extern void SHGetPropertyStoreFromParsingName(string path, IntPtr context, int flags, ref Guid type, out IPropertyStore store);

    public static void SetAppId(string path, string id) {
        const int ReadWrite = 2;
        const short Text = 31;
        Key key = new Key { Format = new Guid("9F4C2855-9F79-4B39-A8D0-E1D42DE1D5F3"), Id = 5 };
        Value value = new Value { Type = Text, Text = Marshal.StringToCoTaskMemUni(id) };
        Guid type = typeof(IPropertyStore).GUID;
        IPropertyStore store;

        SHGetPropertyStoreFromParsingName(path, IntPtr.Zero, ReadWrite, ref type, out store);
        store.SetValue(ref key, ref value);
        store.Commit();
        Marshal.ReleaseComObject(store);
        Marshal.FreeCoTaskMem(value.Text);
    }
}
'@
    }
    [P2srShortcut]::SetAppId($Path, 'P2SR.Client')
}

# a Windows shortcut (.lnk) to a file in the client folder.
function New-Shortcut([string]$Path, [string]$Target, [string]$Arguments, [string]$Description) {
    New-Item -ItemType Directory -Force (Split-Path -Parent $Path) | Out-Null
    $shortcut = (New-Object -ComObject WScript.Shell).CreateShortcut($Path)
    $shortcut.TargetPath = $Target
    $shortcut.Arguments = $Arguments
    $shortcut.WorkingDirectory = Split-Path -Parent $Target
    $shortcut.Description = $Description
    $shortcut.Save()
}

# the client lives in its own folder and never touches the Portal 2 install;
# it finds the game through Steam's library files.
if (-not $Destination) {
    $Destination = if ($IsLinux) {
        $base = if ($env:XDG_DATA_HOME) { $env:XDG_DATA_HOME } else { Join-Path $HOME '.local/share' }
        Join-Path $base 'p2sr-client'
    } else {
        Join-Path $env:LOCALAPPDATA 'Programs/P2SR Client'
    }
}

# refuse any folder inside the game.
$folder = [IO.Path]::GetFullPath($Destination)
while ($folder) {
    foreach ($name in 'portal2.exe', 'portal2.sh', 'portal2_linux') {
        if (Test-Path -LiteralPath (Join-Path $folder $name)) {
            throw "$Destination is inside the Portal 2 install at $folder; install the client outside the game."
        }
    }
    $folder = Split-Path -Parent $folder
}

if ($Uninstall) {
    $client = [IO.Path]::GetFullPath($Destination).TrimEnd('\', '/')
    if ($IsLinux) {
        # install.sh removes its entries and the folder.
        if (Test-Path -LiteralPath (Join-Path $client 'install.sh')) {
            Invoke-LinuxEntries $client @('--uninstall', $client)
            return
        }
    } else {
        Remove-Item -LiteralPath (Join-Path $DesktopFolder "$appName.lnk") -Force -ErrorAction SilentlyContinue
        if (Test-Path -LiteralPath $MenuFolder) { Remove-Item -LiteralPath $MenuFolder -Recurse -Force }
        # the setup's entry in Windows' list of apps, when it installed this folder first.
        $entry = "HKCU:\Software\Microsoft\Windows\CurrentVersion\Uninstall\${appName}_is1"
        $installed = Get-ItemProperty -LiteralPath $entry -ErrorAction SilentlyContinue
        if ($installed -and $installed.InstallLocation.TrimEnd('\') -eq $client) { Remove-Item -LiteralPath $entry -Recurse -Force }
    }
    # only a folder that holds the client, never one it was pointed at by
    # mistake, nor the user data folder.
    $userData = if ($IsLinux) {
        $base = if ($env:XDG_DATA_HOME -like '/*') { $env:XDG_DATA_HOME } else { Join-Path $HOME '.local/share' }
        Join-Path $base 'p2sr-client'
    } else {
        Join-Path $env:APPDATA 'P2SR Client'
    }
    if ($client -eq [IO.Path]::GetFullPath($userData).TrimEnd('\', '/')) {
        throw "$client is also the user data folder; delete the client's files there by hand."
    }
    if (Test-Path -LiteralPath (Join-Path $client $boot)) {
        Set-Location -LiteralPath ([IO.Path]::GetTempPath())
        Remove-Item -LiteralPath $client -Recurse -Force
    }
    Write-Host "Removed P2SR Client from $client and its shortcuts. Portal 2 and Steam weren't changed; your settings and runs stay in the user data folder."
    return
}

# no build folder given: the package this sits in, or the repository's build.
$repo = Split-Path -Parent $PSScriptRoot
if (-not $BuildDirectory) {
    $BuildDirectory = if (Test-Path -LiteralPath (Join-Path $PSScriptRoot $boot)) {
        $PSScriptRoot
    } else {
        $preset = if ($IsLinux) { 'linux-x86' } else { 'vs2022-x86' }
        Join-Path $repo "build/$preset/$Configuration"
    }
}
foreach ($name in $boot, $core, 'ui', 'triggers', 'mods', 'viewsnaps') {
    if (-not (Test-Path -LiteralPath (Join-Path $BuildDirectory $name))) {
        throw "$name was not found in $BuildDirectory; run scripts/build.ps1 first, or run this from the extracted package."
    }
}

# copy the client over, unless it is already there.
New-Item -ItemType Directory -Force $Destination | Out-Null
$source = (Resolve-Path -LiteralPath $BuildDirectory).Path.TrimEnd('\', '/')
$target = (Resolve-Path -LiteralPath $Destination).Path.TrimEnd('\', '/')
if ($source -ne $target) {
    # the binaries, the version and, from a package, its notices and icon;
    # the debug symbols when a build has them.
    foreach ($name in $boot, $core, $splash, 'version.txt', 'p2sr_core.pdb', 'README.md', 'LICENSE.txt', 'THIRD_PARTY_NOTICES.md', 'p2sr.png') {
        $file = Join-Path $source $name
        if (Test-Path -LiteralPath $file) { Copy-Item -LiteralPath $file -Destination (Join-Path $target $name) -Force }
    }
    # the UI documents, styles and fonts, the base trigger sets and
    # viewsnap routes, the first-party mods (the LiveSplit bridge, #174), the
    # DXVK (#383), the approved run saves (#398) and the startup film sit next to the core; each
    # replaces the one an older install left. On Linux mods/, triggers/ and
    # viewsnaps/ may hold the player's own files (the client folder is the
    # data folder there), so only what the package has is replaced in them,
    # as install.sh does.
    foreach ($name in 'ui', 'triggers', 'mods', 'viewsnaps', 'dxvk', 'saves', 'splash') {
        $from = Join-Path $source $name
        if (-not (Test-Path -LiteralPath $from)) { continue }
        $to = Join-Path $target $name
        $holdsPlayerFiles = $name -in 'mods', 'triggers', 'viewsnaps'

        if (($IsLinux -or $KeepPlayerFiles) -and $holdsPlayerFiles) {
            New-Item -ItemType Directory -Force $to | Out-Null
            foreach ($item in Get-ChildItem -LiteralPath $from -Force) {
                $old = Join-Path $to $item.Name
                if (Test-Path -LiteralPath $old) { Remove-Item -LiteralPath $old -Recurse -Force }
                Copy-Item -LiteralPath $item.FullName -Destination $old -Recurse -Force
            }
            continue
        }
        if (Test-Path -LiteralPath $to) { Remove-Item -LiteralPath $to -Recurse -Force }
        Copy-Item -LiteralPath $from -Destination $to -Recurse -Force
    }
    # a build has no DXVK of its own: the repository's script fetches the pinned one.
    $dxvkScript = Join-Path $PSScriptRoot 'lib/dxvk.ps1'
    if (-not (Test-Path -LiteralPath (Join-Path $source 'dxvk')) -and (Test-Path -LiteralPath $dxvkScript)) {
        . $dxvkScript
        Copy-BundledDxvk -Repository $repo -ClientFolder $target
    }
    # nor the run saves: the repository's script fetches the approved ones.
    # Without them the build still installs; the Fullgame screen says they
    # are missing.
    $savesScript = Join-Path $PSScriptRoot 'lib/run_saves.ps1'
    if (-not (Test-Path -LiteralPath (Join-Path $source 'saves')) -and (Test-Path -LiteralPath $savesScript)) {
        . $savesScript
        try {
            Copy-BundledRunSaves -Repository $repo -ClientFolder $target
        } catch {
            Write-Warning "The run saves weren't added: $_"
        }
    }
    # nor the pictures behind the menus, which stay dark without them.
    $picturesScript = Join-Path $PSScriptRoot 'lib/menu_pictures.ps1'
    if (-not (Test-Path -LiteralPath (Join-Path $source 'ui/theme/game')) -and (Test-Path -LiteralPath $picturesScript)) {
        . $picturesScript
        try {
            Copy-BundledMenuPictures -Repository $repo -ClientFolder $target
        } catch {
            Write-Warning "The pictures behind the menus weren't added: $_"
        }
    }
    # nor the startup film. without it the build still installs, and the boot screen shows.
    $filmScript = Join-Path $PSScriptRoot 'lib/startup_film.ps1'
    $filmMissing = (Test-Path -LiteralPath (Join-Path $source $splash)) -and -not (Test-Path -LiteralPath (Join-Path $source 'splash'))
    if ($filmMissing -and (Test-Path -LiteralPath $filmScript)) {
        . $filmScript
        try {
            Copy-BundledStartupFilm -Repository $repo -ClientFolder $target
        } catch {
            # an older install's film doesn't fit this player.
            Remove-Item -LiteralPath (Join-Path $target 'splash') -Recurse -Force -ErrorAction SilentlyContinue
            Write-Warning "The startup film wasn't added: $_"
        }
    }
}
# the installer stays with the client, for updating its shortcuts and for
# uninstalling: install.ps1 on Windows (Uninstall.cmd runs it), install.sh on Linux.
$installer = if ($IsLinux) { 'install.sh' } else { 'install.ps1' }
if ((Resolve-Path -LiteralPath $PSScriptRoot).Path.TrimEnd('\', '/') -ne $target) {
    Copy-Item -LiteralPath (Join-Path $PSScriptRoot $installer) -Destination (Join-Path $target $installer) -Force
}
if ($IsLinux) {
    & chmod +x (Join-Path $target $boot) (Join-Path $target $installer)
    if (Test-Path -LiteralPath (Join-Path $target $splash)) { & chmod +x (Join-Path $target $splash) }
} else {
    $uninstaller = @(
        '@echo off',
        'rem Removes P2SR Client: its shortcuts and this folder. Settings and runs stay in the user data folder.',
        'echo This removes P2SR Client and its shortcuts. Close this window to keep it.',
        'pause',
        'cd /d "%TEMP%" & powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0install.ps1" -Uninstall -Destination "%~dp0." & pause & exit /b'
    )
    Set-Content -LiteralPath (Join-Path $target 'Uninstall.cmd') -Value $uninstaller -Encoding ascii
    # files from a downloaded zip are marked as from the internet; the client's own are trusted.
    Get-ChildItem -LiteralPath $target -Recurse -File | Unblock-File
}

$version = ''
$versionFile = Join-Path $target 'version.txt'
if (Test-Path -LiteralPath $versionFile) { $version = ' ' + (Get-Content -LiteralPath $versionFile -TotalCount 1).Trim() }
Write-Host "Installed P2SR Client$version into $target."

# the shortcuts start the client, which finds Portal 2 through Steam and adds
# the switches it needs (-vulkan among them, src/boot/boot_launch.h).
if ($NoShortcuts) { return }
if ($IsLinux) {
    Invoke-LinuxEntries $target @($target)
    return
}
$client = Join-Path $target $boot
New-Shortcut (Join-Path $DesktopFolder "$appName.lnk") $client '' 'Start Portal 2 with P2SR Client'
New-Shortcut (Join-Path $MenuFolder "$appName.lnk") $client '' 'Start Portal 2 with P2SR Client'
# not the safe mode's: it is another button, or a pin of the game could be taken for it.
Set-AppId (Join-Path $DesktopFolder "$appName.lnk")
Set-AppId (Join-Path $MenuFolder "$appName.lnk")
New-Shortcut (Join-Path $MenuFolder "$appName (safe mode).lnk") $client '-p2sr_safe' 'Start Portal 2 with P2SR Client and every mod off'
New-Shortcut (Join-Path $MenuFolder "Uninstall $appName.lnk") (Join-Path $target 'Uninstall.cmd') '' 'Remove P2SR Client and its shortcuts'
Write-Host "Start it with the $appName shortcut on your desktop or in the Start menu; $appName (safe mode) there starts it with every mod off."
Write-Host "To have it in your Steam library too, add $client in Steam with Games > Add a Non-Steam Game to My Library."
Write-Host "Portal 2 and Steam weren't changed. To uninstall, use Uninstall $appName in the Start menu."

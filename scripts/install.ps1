# Installs P2SR Client into its own folder and shows the Steam launch option.
# It installs from the release package it sits in (run Install.cmd, or this
# script, from the extracted package), or from a build in the repository
# (scripts/build.ps1). Nothing is written to the game folder or to Steam: the
# launch option is printed for the player to paste. Running it again updates
# the client in place; the user data folder is never touched. Works in
# Windows PowerShell 5.1 and PowerShell 7.
param(
    [string]$Destination = '',
    [ValidateSet('Release','Debug')][string]$Configuration = 'Release',
    # a build folder or an extracted package; by default the package this
    # script sits in, else the repository's build.
    [string]$BuildDirectory = '',
    # also put the launch option on the clipboard (Windows; Install.cmd does).
    [switch]$CopyLaunchOption
)
$ErrorActionPreference = 'Stop'

$boot = if ($IsLinux) { 'p2sr' } else { 'p2sr.exe' }
$core = if ($IsLinux) { 'p2sr_core.so' } else { 'p2sr_core.dll' }

# the client lives in its own folder and never touches the Portal 2 install;
# Steam hands the boot binary the game's path through %command%.
if (-not $Destination) {
    $Destination = if ($IsLinux) {
        $base = if ($env:XDG_DATA_HOME) { $env:XDG_DATA_HOME } else { Join-Path $HOME '.local/share' }
        Join-Path $base 'p2sr-client'
    } else {
        Join-Path $env:LOCALAPPDATA 'Programs\P2SR Client'
    }
}
$folder = [IO.Path]::GetFullPath($Destination)
while ($folder) {
    foreach ($name in 'portal2.exe', 'portal2.sh', 'portal2_linux') {
        if (Test-Path -LiteralPath (Join-Path $folder $name)) {
            throw "$Destination is inside the Portal 2 install at $folder; install the client outside the game."
        }
    }
    $folder = Split-Path -Parent $folder
}

$repo = Split-Path -Parent $PSScriptRoot
if (-not $BuildDirectory) {
    $BuildDirectory = if (Test-Path -LiteralPath (Join-Path $PSScriptRoot $boot)) {
        $PSScriptRoot
    } else {
        $preset = if ($IsLinux) { 'linux-x86' } else { 'vs2022-x86' }
        Join-Path $repo "build/$preset/$Configuration"
    }
}
foreach ($name in $boot, $core, 'ui', 'triggers', 'mods') {
    if (-not (Test-Path -LiteralPath (Join-Path $BuildDirectory $name))) {
        throw "$name was not found in $BuildDirectory; run scripts/build.ps1 first, or run this from the extracted package."
    }
}

New-Item -ItemType Directory -Force $Destination | Out-Null
$source = (Resolve-Path -LiteralPath $BuildDirectory).Path.TrimEnd('\', '/')
$target = (Resolve-Path -LiteralPath $Destination).Path.TrimEnd('\', '/')
if ($source -ne $target) {
    # the binaries, the version and, from a package, its notices and icon;
    # the debug symbols when a build has them.
    foreach ($name in $boot, $core, 'version.txt', 'p2sr_core.pdb', 'README.md', 'LICENSE.txt', 'THIRD_PARTY_NOTICES.md', 'p2sr.png') {
        $file = Join-Path $source $name
        if (Test-Path -LiteralPath $file) { Copy-Item -LiteralPath $file -Destination (Join-Path $target $name) -Force }
    }
    # the UI documents, styles and fonts, the base trigger sets, the
    # first-party mods (the LiveSplit bridge, #174), the newer DXVK (#383) and
    # the approved run saves (#398) sit next to the core; each replaces the
    # one an older install left.
    foreach ($name in 'ui', 'triggers', 'mods', 'dxvk', 'saves') {
        $from = Join-Path $source $name
        if (-not (Test-Path -LiteralPath $from)) { continue }
        $to = Join-Path $target $name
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
}
if ($IsLinux) {
    & chmod +x (Join-Path $target $boot)
} else {
    # files from a downloaded zip are marked as from the internet; the client's own are trusted.
    Get-ChildItem -LiteralPath $target -Recurse -File | Unblock-File
}

$version = ''
$versionFile = Join-Path $target 'version.txt'
if (Test-Path -LiteralPath $versionFile) { $version = ' ' + (Get-Content -LiteralPath $versionFile -TotalCount 1).Trim() }
$launch = "`"$(Join-Path $target $boot)`" %command% -vulkan"
Write-Host "Installed P2SR Client$version into $target."
Write-Host 'Set this as the Portal 2 launch option in Steam (Portal 2 > Properties > General > Launch options):'
Write-Host "  $launch"
if ($CopyLaunchOption -and -not $IsLinux) {
    Set-Clipboard -Value $launch
    Write-Host 'It is on the clipboard: paste it there.'
}
Write-Host 'To uninstall, clear the launch option and delete that folder; the game was not changed.'

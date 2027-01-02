# Packs a build into the release packages (docs/releasing.md): the client
# folder for this OS (a .zip on Windows, a .tar.gz on Linux, which keeps the
# boot binary executable), the easy way to install it (a setup .exe on Windows,
# a .desktop file on Linux) and the mod SDK, each with a .sha256 file. The client's
# are named after the version the build was made with (version.txt next to the
# binaries; CMakeLists.txt, P2SR_VERSION), the SDK after the mod API's. Works in
# Windows PowerShell 5.1 and PowerShell 7.
param(
    [ValidateSet('Release','Debug')][string]$Configuration = 'Release',
    [string]$BuildDirectory = '',
    [string]$OutputDirectory = '',
    # packs a build that has the in-game test mode, for a game test of the package itself. never for a player.
    [switch]$AllowTestMode
)
$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent $PSScriptRoot
. (Join-Path $PSScriptRoot 'lib/dxvk.ps1')
. (Join-Path $PSScriptRoot 'lib/inno.ps1')
. (Join-Path $PSScriptRoot 'lib/menu_pictures.ps1')
. (Join-Path $PSScriptRoot 'lib/run_saves.ps1')
. (Join-Path $PSScriptRoot 'lib/startup_film.ps1')
. (Join-Path $PSScriptRoot 'lib/test_mode.ps1')

$platform = if ($IsLinux) { 'linux-x86' } else { 'win32' }
$boot = if ($IsLinux) { 'p2sr' } else { 'p2sr.exe' }
$core = if ($IsLinux) { 'p2sr_core.so' } else { 'p2sr_core.dll' }
$splash = if ($IsLinux) { 'p2sr_splash' } else { 'p2sr_splash.exe' }

# find the build and check it is complete.
if (-not $BuildDirectory) {
    $preset = if ($IsLinux) { 'linux-x86' } else { 'vs2022-x86' }
    $BuildDirectory = Join-Path $repo "build/$preset/$Configuration"
}

# the binaries.
foreach ($name in $boot, $core, 'version.txt') {
    if (-not (Test-Path -LiteralPath (Join-Path $BuildDirectory $name))) {
        throw "$name was not found in $BuildDirectory; run scripts/build.ps1 first."
    }
}
if (-not $AllowTestMode -and (Test-InGameTests (Join-Path $BuildDirectory $core))) {
    throw "$core in $BuildDirectory has the in-game test mode, which no player may get; run scripts/build.ps1 with -Player first."
}
$version = (Get-Content -LiteralPath (Join-Path $BuildDirectory 'version.txt') -TotalCount 1).Trim()
if (-not $OutputDirectory) { $OutputDirectory = Join-Path $repo 'out' }
New-Item -ItemType Directory -Force $OutputDirectory | Out-Null
$OutputDirectory = (Resolve-Path -LiteralPath $OutputDirectory).Path

# a file's checksum next to it, in sha256sum's format, so `sha256sum -c` checks it.
function Write-Checksum([string]$Path) {
    $hash = (Get-FileHash -LiteralPath $Path -Algorithm SHA256).Hash.ToLowerInvariant()
    "$hash  $(Split-Path -Leaf $Path)" | Set-Content -LiteralPath "$Path.sha256" -Encoding ascii
}

# the package is the whole client folder; it is extracted (or installed with
# install.ps1) anywhere outside the game install, never into it.
$stage = Join-Path $repo '.tools/package-stage'
if (Test-Path -LiteralPath $stage) { Remove-Item -LiteralPath $stage -Recurse -Force }
New-Item -ItemType Directory -Force $stage | Out-Null

foreach ($name in $boot, $core, 'version.txt') {
    Copy-Item -LiteralPath (Join-Path $BuildDirectory $name) -Destination $stage -Force
}
# the UI, the base trigger sets, the first-party mods (#174) and the base
# viewsnap routes sit next to the core.
foreach ($folder in 'ui', 'triggers', 'mods', 'viewsnaps') {
    $source = Join-Path $BuildDirectory $folder
    if (-not (Test-Path -LiteralPath $source)) { throw "$folder was not found in $BuildDirectory; run scripts/build.ps1 first." }
    Copy-Item -LiteralPath $source -Destination (Join-Path $stage $folder) -Recurse -Force
}
# the pictures behind the menus, part of the theme.
Copy-BundledMenuPictures -Repository $repo -ClientFolder $stage
# the startup film and its player, on the systems that have one.
$player = Join-Path $BuildDirectory $splash
if (Test-Path -LiteralPath $player) {
    Copy-Item -LiteralPath $player -Destination $stage -Force
    Copy-BundledStartupFilm -Repository $repo -ClientFolder $stage
}
# the DXVK the client draws through (#383), with its license.
Copy-BundledDxvk -Repository $repo -ClientFolder $stage
# the approved Vault and Container Ride saves the Fullgame screen starts from (#398).
Copy-BundledRunSaves -Repository $repo -ClientFolder $stage
Copy-Item -LiteralPath (Join-Path $repo 'README.md') -Destination $stage -Force
Copy-Item -LiteralPath (Join-Path $repo 'THIRD_PARTY_NOTICES.md') -Destination $stage -Force
Copy-Item -LiteralPath (Join-Path $repo 'LICENSE') -Destination (Join-Path $stage 'LICENSE.txt') -Force
# the client's icon, for a desktop entry or shortcut (the .exe carries its own).
Copy-Item -LiteralPath (Join-Path $repo 'res/p2sr.png') -Destination $stage -Force
# the installer copies the extracted folder into the client's own folder and
# adds the shortcuts that start it: install.sh (the applications menu
# entries) on Linux, install.ps1 (desktop and Start menu) on Windows, where
# Install.cmd runs it with a double-click.
# pack the folder: tar keeps the executable bit, Windows gets a zip.
if ($IsLinux) {
    Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'install.sh') -Destination $stage -Force
    & chmod +x (Join-Path $stage 'install.sh')
} else {
    Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'install.ps1') -Destination $stage -Force
    $cmd = @(
        '@echo off',
        'rem Installs P2SR Client into %LOCALAPPDATA%\Programs\P2SR Client and adds its desktop and Start menu shortcuts.',
        'powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0install.ps1"',
        'pause'
    )
    Set-Content -LiteralPath (Join-Path $stage 'Install.cmd') -Value $cmd -Encoding ascii
}

if ($IsLinux) {
    $output = Join-Path $OutputDirectory "p2sr-client-$version-$platform.tar.gz"
    Remove-Item -LiteralPath $output -Force -ErrorAction SilentlyContinue
    & chmod +x (Join-Path $stage $boot)
    if (Test-Path -LiteralPath (Join-Path $stage $splash)) { & chmod +x (Join-Path $stage $splash) }
    & tar -czf $output -C $stage .
    if ($LASTEXITCODE -ne 0) { throw "tar couldn't write $output" }
} else {
    $output = Join-Path $OutputDirectory "p2sr-client-$version-$platform.zip"
    Remove-Item -LiteralPath $output -Force -ErrorAction SilentlyContinue
    $stageItems = Get-ChildItem -LiteralPath $stage -Force | Select-Object -ExpandProperty FullName
    Compress-Archive -LiteralPath $stageItems -DestinationPath $output -Force
}
Write-Checksum $output
Write-Host "Packaged $output"
Write-Host "Contents: $((Get-ChildItem -LiteralPath $stage -Force | Select-Object -ExpandProperty Name) -join ', ')"

# what most players take (#1986): on Windows a setup with the same files, on
# Linux a file whose double-click downloads the newest tarball and installs it.
if ($IsLinux) {
    $easy = Join-Path $OutputDirectory 'Install-P2SR-Client.desktop'
    Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'Install-P2SR-Client.desktop') -Destination $easy -Force
} else {
    $easy = Join-Path $OutputDirectory "p2sr-client-$version-setup.exe"
    New-Setup $repo $stage $version $easy
}
Write-Checksum $easy
Write-Host "Packaged $easy"

# the mod SDK: sdk/, the MIT-licensed example mods and the mod docs, in the
# repository's layout so the examples' CMake finds sdk/ and the docs' links work.
# The same files on every OS, so either build's zip will do. A mod works by the API's
# version, not the client's, so that is the one in its name.
$header = Get-Content -LiteralPath (Join-Path $repo 'sdk/p2sr_mod.h') -Raw
$numbers = foreach ($part in 'MAJOR', 'MINOR') {
    if ($header -notmatch "#define P2SR_API_VERSION_$part +(\d+)") { throw "sdk/p2sr_mod.h has no P2SR_API_VERSION_$part" }
    $Matches[1]
}
$sdkOutput = Join-Path $OutputDirectory "p2sr-sdk-$($numbers -join '.').zip"
$sdkStage = Join-Path $repo '.tools/package-sdk'
if (Test-Path -LiteralPath $sdkStage) { Remove-Item -LiteralPath $sdkStage -Recurse -Force }
foreach ($item in 'sdk', 'examples/mods/hud_theme', 'examples/mods/hud_value', 'docs/modding.md', 'docs/licensing-mods.md') {
    $target = Join-Path $sdkStage $item
    New-Item -ItemType Directory -Force (Split-Path $target) | Out-Null
    Copy-Item -LiteralPath (Join-Path $repo $item) -Destination $target -Recurse -Force
}
$sdkItems = Get-ChildItem -LiteralPath $sdkStage -Force | Select-Object -ExpandProperty FullName
Remove-Item -LiteralPath $sdkOutput -Force -ErrorAction SilentlyContinue
Compress-Archive -LiteralPath $sdkItems -DestinationPath $sdkOutput -Force
Write-Checksum $sdkOutput
Write-Host "Packaged $sdkOutput"

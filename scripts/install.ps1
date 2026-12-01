param(
    [string]$Destination = '',
    [ValidateSet('Release','Debug')][string]$Configuration = 'Release',
    [string]$BuildDirectory = ''
)
$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent $PSScriptRoot
. (Join-Path $PSScriptRoot 'lib/dxvk.ps1')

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
if (-not $BuildDirectory) {
    $preset = if ($IsLinux) { 'linux-x86' } else { 'vs2022-x86' }
    $BuildDirectory = Join-Path $repo "build/$preset/$Configuration"
}

New-Item -ItemType Directory -Force $Destination | Out-Null
foreach ($name in $boot, $core) {
    $source = Join-Path $BuildDirectory $name
    if (-not (Test-Path -LiteralPath $source)) { throw "build not found: $source; run scripts/build.ps1 first." }
    Copy-Item -LiteralPath $source -Destination (Join-Path $Destination $name) -Force
}
# the UI documents, styles and fonts, the base trigger sets and the first-party
# mods (the LiveSplit bridge, #174) sit next to the core.
foreach ($folder in 'ui', 'triggers', 'mods') {
    $source = Join-Path $BuildDirectory $folder
    if (-not (Test-Path -LiteralPath $source)) { throw "build not found: $source; run scripts/build.ps1 first." }
    $target = Join-Path $Destination $folder
    if (Test-Path -LiteralPath $target) { Remove-Item -LiteralPath $target -Recurse -Force }
    Copy-Item -LiteralPath $source -Destination $target -Recurse -Force
}
# the newer DXVK the Newer DXVK setting loads (#383).
Copy-BundledDxvk -Repository $repo -ClientFolder $Destination
$pdb = Join-Path $BuildDirectory 'p2sr_core.pdb'
if (-not $IsLinux -and (Test-Path -LiteralPath $pdb)) {
    Copy-Item -LiteralPath $pdb -Destination (Join-Path $Destination 'p2sr_core.pdb') -Force
}
if ($IsLinux) { & chmod +x (Join-Path $Destination $boot) }

$target = Join-Path $Destination $boot
Write-Host "Installed P2SR Client into $Destination."
Write-Host 'Set this as the Portal 2 launch option in Steam:'
Write-Host "  `"$target`" %command% -vulkan"
Write-Host 'To uninstall, clear the launch option and delete that folder; the game was not changed.'

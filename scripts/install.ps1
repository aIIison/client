param(
    [Parameter(Mandatory)][string]$GameRoot,
    [ValidateSet('Release','Debug')][string]$Configuration = 'Release',
    [string]$BuildDirectory = ''
)
$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent $PSScriptRoot

$boot = if ($IsLinux) { 'p2sr' } else { 'p2sr.exe' }
$core = if ($IsLinux) { 'p2sr_core.so' } else { 'p2sr_core.dll' }
$launcher = if ($IsLinux) { 'portal2.sh' } else { 'portal2.exe' }

if (-not (Test-Path -LiteralPath (Join-Path $GameRoot $launcher))) {
    throw "$launcher was not found in $GameRoot; pass the Portal 2 install folder."
}
if (-not $BuildDirectory) {
    $preset = if ($IsLinux) { 'linux-x86' } else { 'vs2022-x86' }
    $BuildDirectory = Join-Path $repo "build/$preset/$Configuration"
}

# the client sits in the game root beside the stock launcher, which it never
# replaces: removing these files restores the unmodified game.
foreach ($name in $boot, $core) {
    $source = Join-Path $BuildDirectory $name
    if (-not (Test-Path -LiteralPath $source)) { throw "build not found: $source" }
    Copy-Item -LiteralPath $source -Destination (Join-Path $GameRoot $name) -Force
}
$pdb = Join-Path $BuildDirectory 'p2sr_core.pdb'
if (-not $IsLinux -and (Test-Path -LiteralPath $pdb)) {
    Copy-Item -LiteralPath $pdb -Destination (Join-Path $GameRoot 'p2sr_core.pdb') -Force
}
if ($IsLinux) { & chmod +x (Join-Path $GameRoot $boot) }

$target = Join-Path $GameRoot $boot
Write-Host "Installed P2SR Client into $GameRoot."
Write-Host 'Set this as the Portal 2 launch option in Steam:'
Write-Host "  `"$target`" %command% -vulkan"

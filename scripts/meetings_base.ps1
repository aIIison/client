param(
    # the Portal 2 folder (the one holding portal2.exe); found in the Steam libraries when empty.
    [string]$GameRoot = '',
    [ValidateSet('Release','Debug')][string]$Configuration = 'Release',
    [string]$BuildDirectory = '',
    # only these maps (mp_coop_laser_2 ...); every coop challenge mode chamber when empty.
    [string[]]$Maps = @()
)
$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent $PSScriptRoot

# regenerates src/features/meetings/base/<map>.meetings.json from the maps'
# entity lumps (docs/re/coop_meetings.md). the maps are read where the game
# keeps them and never copied or changed; only the derived files are
# committed. each file's hand entries and verdicts ("hand": true) are kept.
. (Join-Path $PSScriptRoot 'lib/game_process.ps1')
if (-not $GameRoot) { $GameRoot = Find-GameRoot }

if (-not $BuildDirectory) {
    $preset = if ($IsLinux) { 'linux-x86' } else { 'vs2022-x86' }
    $BuildDirectory = Join-Path $repo "build/$preset/$Configuration"
}
$tool = Join-Path $BuildDirectory $(if ($IsLinux) { 'meetings_import' } else { 'meetings_import.exe' })
if (-not (Test-Path -LiteralPath $tool)) { throw "meetings_import was not found in $BuildDirectory; run scripts/build.ps1 first." }

$out = Join-Path $repo 'src/features/meetings/base'
New-Item -ItemType Directory -Force $out | Out-Null
& $tool $GameRoot $out @Maps
if ($LASTEXITCODE -ne 0) { throw 'meetings_import failed' }
Write-Host "Wrote $out from the maps in $GameRoot; a file with unclassified logic needs a hand entry or verdict."

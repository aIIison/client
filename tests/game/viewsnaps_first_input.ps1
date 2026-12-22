#!/usr/bin/env pwsh
# viewsnaps (#1378): runs tests/game/viewsnaps_first_input.cfg in one hidden
# start (scripts/game_test.ps1) and checks the game's console log: the CM
# load's snap set the count divider before the game's first read of the mouse
# in the map (no later than the read count the map loaded with), and the snap
# was armed by the map load, not by the level start's frame.
# Windows and Linux (#1289). Exit code 0 when it holds.
#
#   powershell -File tests/game/viewsnaps_first_input.ps1
param(
    [string]$Build = '',
    [string]$Game = ''
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$data = Join-Path ([IO.Path]::GetTempPath()) ('p2sr-viewsnaps-first-' + [guid]::NewGuid().ToString('N'))
$common = @{ DataFolder = $data }
if ($Build) { $common.Build = $Build }
if ($Game) { $common.Game = $Game }

& (Join-Path $repo 'scripts/game_test.ps1') -Script (Join-Path $PSScriptRoot 'viewsnaps_first_input.cfg') @common | Out-Null
$console = Join-Path $data 'logs/console.log'
$log = if (Test-Path -LiteralPath $console) { [IO.File]::ReadAllText($console) } else { '' }
Remove-Item -LiteralPath $data -Recurse -Force -ErrorAction SilentlyContinue

function Get-After([string]$Check, [string]$Pattern) {
    $at = $log.IndexOf("viewsnaps check $Check")
    if ($at -lt 0) { return $null }
    [regex]::Match($log.Substring($at), $Pattern)
}

$level = Get-After 'level' 'count divider: (\d+) (\d+), carry -?\d+ -?\d+, set at read (\d+) of (\d+), map loaded at read (\d+)'
$armed = Get-After 'level' 'armed 1 of 1, .*, armed at the map load'
$ok = $level -and $level.Success -and $armed -and $armed.Success
if ($level -and $level.Success) {
    $setAt = [uint64]$level.Groups[3].Value
    $reads = [uint64]$level.Groups[4].Value
    $mapRead = [uint64]$level.Groups[5].Value
    Write-Host "map loaded at read $mapRead; divider $($level.Groups[1].Value) $($level.Groups[2].Value) set at read $setAt of $reads; armed at the map load: $($armed.Success)"
    $ok = $ok -and $setAt -le $mapRead
}
if ($ok) { Write-Host 'PASS: the snap was armed before the first read of the map'; exit 0 }
Write-Host 'FAIL'
Write-Host $log
exit 1

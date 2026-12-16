#!/usr/bin/env pwsh
# Values by place (#1269): in a hidden run of scripts/game_test.ps1, the HUD
# row is off on Portal Gun (sp_a1_intro3) only; console.log must show
# - on that map: the place holding and the HUD row at 0;
# - on the next map (sp_a1_intro4): the row back at its own value, 1, and
#   no place holding.
# Exit code 0 when every check holds.
#
#   pwsh tests/game/by_place.ps1
param(
    [string]$Build = '',
    [string]$Game = ''
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)

$data = Join-Path ([IO.Path]::GetTempPath()) ('p2sr-test-data-by-place-' + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Force -Path $data | Out-Null
$script = Join-Path $data 'by_place.cfg'
$lines = @(
    'p2sr_wait 30'
    'p2sr_by_place feature_hud clear'
    'p2sr_by_place feature_hud add @sp_a1_intro3 0'
    'map sp_a1_intro3'
    'p2sr_wait_event level_start 180'
    'p2sr_wait 30'
    'echo MARK place map'
    'p2sr_by_place feature_hud'
    'p2sr_feature hud'
    'map sp_a1_intro4'
    'p2sr_wait_event level_start 180'
    'p2sr_wait 30'
    'echo MARK next map'
    'p2sr_by_place feature_hud'
    'p2sr_feature hud'
    'echo MARK end'
    'p2sr_by_place feature_hud clear'
    'p2sr_pass'
)
[IO.File]::WriteAllText($script, ($lines -join "`n") + "`n")

$arguments = @{ Script = $script; DataFolder = $data; TimeoutSeconds = 420 }
if ($Build) { $arguments.Build = $Build }
if ($Game) { $arguments.Game = $Game }
$output = & (Join-Path $repo 'scripts/game_test.ps1') @arguments 6>&1 | ForEach-Object { "$_" }
$output | ForEach-Object { Write-Host $_ }
$console = Join-Path $data 'logs/console.log'
$log = @()
if (Test-Path -LiteralPath $console) { $log = @(Get-Content -LiteralPath $console -Encoding UTF8 | ForEach-Object { $_.Trim() }) }
Remove-Item -Recurse -Force -LiteralPath $data -ErrorAction SilentlyContinue

# the lines between two markers.
function Get-Between([string]$From, [string]$To) {
    $at = [array]::IndexOf($log, $From)
    $end = [array]::IndexOf($log, $To)
    if ($at -lt 0 -or $end -le $at) { return '' }
    return ($log[($at + 1)..($end - 1)] -join "`n")
}

$placeMap = Get-Between 'MARK place map' 'MARK next map'
$nextMap = Get-Between 'MARK next map' 'MARK end'
$checks = [ordered]@{
    'the place holds on its map' = $placeMap -match 'by place: feature_hud is On, Portal Gun: Off; here: Portal Gun: Off'
    'and the HUD row is off there' = $placeMap -match '\bhud\s+0\s+off\b'
    'the next map has no place holding' = $nextMap -match 'by place: feature_hud is On, Portal Gun: Off; here: its own value'
    'and the HUD row is back on' = $nextMap -match '\bhud\s+1\s+active\b'
    'the game test passed' = ($output | Select-Object -Last 1) -eq 'PASS'
}

$failed = $false
foreach ($check in $checks.GetEnumerator()) {
    Write-Host ('{0}: {1}' -f ($(if ($check.Value) { 'ok' } else { 'FAIL' })), $check.Key)
    $failed = $failed -or -not $check.Value
}
if ($failed) {
    Write-Host "--- on the place's map:`n$placeMap`n--- on the next map:`n$nextMap"
}
exit $(if ($failed) { 1 } else { 0 })

#!/usr/bin/env pwsh
# viewsnaps (#1286) in two hidden starts that share one user data folder:
# tests/game/viewsnaps.cfg arms, divides, resets, checks the auto count
# divider (aiming 1:1, an armed snap divided per axis), and ends with a snap armed when the game is closed by
# force; tests/game/viewsnaps_restore.cfg then finds the player's values
# back. Checks the console's lines after each "viewsnaps check" echo.
# Windows only (the count divider is, #1165). Exit code 0 when every check
# holds.
#
#   powershell -File tests/game/viewsnaps.ps1
param(
    [string]$Build = '',
    [string]$Game = ''
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$runner = Join-Path $repo 'scripts/game_test.ps1'
$data = Join-Path ([IO.Path]::GetTempPath()) ('p2sr-viewsnaps-' + [guid]::NewGuid().ToString('N'))
$common = @{ DataFolder = $data }
if ($Build) { $common.Build = $Build }
if ($Game) { $common.Game = $Game }

# each start's game console log (-condebug), which -KeepData copies into the folder.
$console = Join-Path $data 'logs/console.log'
$log = ''
foreach ($script in 'viewsnaps.cfg', 'viewsnaps_restore.cfg') {
    & $runner -Script (Join-Path $PSScriptRoot $script) -KeepData @common | Out-Null
    if (Test-Path -LiteralPath $console) { $log += [IO.File]::ReadAllText($console); Remove-Item -LiteralPath $console }
}

# the line a check's echo is followed by: the client's status or divide lines.
function Get-After([string]$Check, [string]$Pattern) {
    $at = $log.IndexOf("viewsnaps check $Check")
    if ($at -lt 0) { return $null }
    $match = [regex]::Match($log.Substring($at), $Pattern)
    if ($match.Success) { $match.Value } else { $null }
}

$checks = [ordered]@{
    'CM load arms Crazy Box'        = Get-After 'cm_armed' 'armed 1 of 1, needs 1 -1 counts, sensitivity [0-9.]+ m_yaw [0-9.]+, saved 2 0.0219999+ 0'
    '499 raw counts give none'      = Get-After 'cm_armed' 'divide raw 499 -499 game 0 0'
    '500 raw counts give one'       = Get-After 'cm_armed' 'divide raw 500 -500 game 1 -1'
    'one up one right lands'        = Get-After 'cm_armed' 'view -58\.4480 -180\.0000 target -58\.4480 -180\.0000 lands'
    'reset puts the values back'    = Get-After 'reset' 'armed 0 of 1, needs 0 0 counts, sensitivity 2 m_yaw 0.0219999999, saved none'
    'divider 1 passes counts'       = Get-After 'reset' 'divide raw 7 -3 game 7 -3'
    'fullgame run load arms nothing'= Get-After 'fullgame_load' 'armed 0 of 1'
    'auto leaves aiming 1:1'        = Get-After 'auto_on' 'sensitivity 2 m_yaw 0.0219999999, saved none, divider 1 1, auto on'
    'auto aiming is undivided'      = Get-After 'auto_on' 'divide raw 500 0 game 500 0'
    'auto divides an armed snap'    = Get-After 'auto_armed' 'armed 1 of 1, .*saved 2 0.0219999+ 0, divider 2045 1328, auto on'
    'auto: one raw count short'     = Get-After 'auto_armed' 'divide raw 2044 -1327 game 0 0'
    'auto: the snap fires'          = Get-After 'auto_armed' 'divide raw 2045 -1328 game 1 -1'
    'auto off: fixed divider back'  = Get-After 'auto_off' 'sensitivity 2 m_yaw [0-9.]+, saved none, divider 1 1, auto off'
    'a key press arms in a run'     = Get-After 'armed_at_close' 'armed 1 of 1, .*divider 500 500, auto off'
    'a killed game gets them back'  = Get-After 'restored' 'armed 0 of 0, needs 0 0 counts, sensitivity 2 m_yaw 0.0219999999, saved none'
}
$failed = 0
foreach ($check in $checks.GetEnumerator()) {
    if ($check.Value) { Write-Host "ok    $($check.Key): $($check.Value)" } else { Write-Host "FAIL  $($check.Key)"; $failed++ }
}
Remove-Item -LiteralPath $data -Recurse -Force -ErrorAction SilentlyContinue
if ($failed) { Write-Host $log; exit 1 }
exit 0

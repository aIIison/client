#!/usr/bin/env pwsh
# A fullgame run's time is its demos' time (#394, #412): runs
# tests/game/fullgame_demos.cfg through scripts/game_test.ps1 with its own
# throwaway user data, then checks that the run's folder holds the two maps'
# demos and that the timer's ticks equal the demos' ticks from the start rule:
# the first demo's ticks after the rule's tick, plus the second demo's. Exit
# code 0 when every check passed.
#
#   pwsh tests/game/fullgame_demos.ps1
param(
    [string]$Build = '',
    [string]$Game = ''
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)

$arguments = @{ Script = (Join-Path $PSScriptRoot 'fullgame_demos.cfg'); KeepData = $true }
if ($Build) { $arguments.Build = $Build }
if ($Game) { $arguments.Game = $Game }
$output = & (Join-Path $repo 'scripts/game_test.ps1') @arguments 6>&1 | ForEach-Object { "$_" }
$output | ForEach-Object { Write-Host $_ }
if ($LASTEXITCODE -ne 0) {
    Write-Host 'FAIL: the game test itself failed'
    exit 1
}
$kept = $output | ForEach-Object { [regex]::Match($_, 'user data kept in (.+)$') } | Where-Object Success | Select-Object -Last 1
$data = $kept.Groups[1].Value.Trim()
$lines = Get-Content -LiteralPath (Join-Path $data 'logs/console.log') -Encoding UTF8

$failed = $false
function Test-Check([string]$name, [bool]$ok, [string]$detail) {
    if ($ok) { Write-Host "ok: $name ($detail)" } else { Write-Host "FAIL: $name ($detail)"; $script:failed = $true }
}

# the run's folder and its two demos. a demo header's playback ticks (after
# the magic, two ints, four 260-byte strings and the playback time) are the
# demo's ticks.
$folders = @(Get-ChildItem -LiteralPath (Join-Path $data 'demos/fullgame/sp') -Directory -ErrorAction SilentlyContinue)
$demos = if ($folders.Count -eq 1) { @(Get-ChildItem -LiteralPath $folders[0].FullName -Filter '*.dem' | Sort-Object Name) } else { @() }
Test-Check 'one run folder with the two maps'' demos' ($demos.Count -eq 2 -and $demos[0].Name -eq '01_sp_a1_intro1.dem' -and $demos[1].Name -eq '02_sp_a1_intro2.dem') (($demos | ForEach-Object Name) -join ', ')
$ticks = @($demos | ForEach-Object { [BitConverter]::ToInt32([IO.File]::ReadAllBytes($_.FullName), 1060) })

# the first demo counts from its first tick (demo_start's tick), and the
# start rule fired on TeleportToView: the run holds the demo's ticks after it.
function Get-Tick([string]$pattern) {
    $match = $lines | ForEach-Object { [regex]::Match($_, $pattern) } | Where-Object Success | Select-Object -First 1
    if ($match) { [int]$match.Groups[1].Value } else { $null }
}
$demoStart = Get-Tick 'event demo_start name=.*p2sr_sp_a1_intro1_\d+ tick=(-?\d+)'
$rule = Get-Tick 'event entity_input target=camera_intro .*input=TeleportToView .*tick=(\d+)'
$timer = Get-Tick 'fullgame: .*, running, [^ ]+ \((\d+) ticks\)'
$split = Get-Tick 'fullgame: .*, last Container Ride at [^ ]+ \((\d+) ticks\)'

if ($ticks.Count -eq 2 -and $null -ne $demoStart -and $null -ne $rule -and $null -ne $timer -and $null -ne $split) {
    $first = $ticks[0] - ($rule - $demoStart)
    $demoTime = $first + $ticks[1]
    Test-Check 'the first map''s split is its demo''s ticks from the start rule' ($split -eq $first) "split $split, demo $($ticks[0]) from tick $demoStart, rule at $rule"
    Test-Check 'the timer is the demos'' ticks from the start rule' ($timer -eq $demoTime) "timer $timer, demos $first + $($ticks[1]) = $demoTime"
} else {
    Test-Check 'the log has the demos'' start, the rule and the run''s time' $false "demo ticks: $($ticks -join ', '), demo start: $demoStart, rule: $rule, timer: $timer, split: $split"
}

if ($failed) { exit 1 }
Write-Host 'PASS'
exit 0

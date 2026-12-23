#!/usr/bin/env pwsh
# You play changed in a running chamber with a recorded partner: one hidden
# run of tests/game/recorded_partner_role.cfg through scripts/game_test.ps1.
# Its log says that each change starts the chamber again once, that the
# player is the other robot (in_forceuser), and that the partner replays the
# other side: the player's robot stands while the partner's moves. The
# Recorded partner row, off and on, starts the chamber again too. Needs the
# network (the boards and the demos). Exit code 0 when every check passed.
#
#   pwsh tests/game/recorded_partner_role.ps1
param(
    [string]$Build = '',
    [string]$Game = ''
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
. (Join-Path $repo 'scripts/lib/test_settings.ps1')
$failed = $false
function Test-Check([string]$name, [bool]$ok, [string]$detail) {
    if ($ok) { Write-Host "ok: $name ($detail)" } else { Write-Host "FAIL: $name ($detail)"; $script:failed = $true }
}
function Get-Matches([string[]]$lines, [string]$pattern) {
    return , @(
        $lines |
            ForEach-Object { [regex]::Match($_, $pattern) } |
            Where-Object Success |
            ForEach-Object { $_.Groups[1].Value }
    )
}

$data = Join-Path ([IO.Path]::GetTempPath()) ('p2sr-test-data-' + [guid]::NewGuid().ToString('N'))
# the detail lines this test reads, over every level change; Exact, so the
# partner moves on whatever the player does.
Write-TestSettings $data "console_details = 1`nrecorded_partner_timing = `"strict`""
# the row's value is the partner's robot: "blue" is You play Orange.
$actions = foreach ($action in @(@(1, 'Play Orange', 'blue'), @(2, 'Play Blue', 'orange'))) {
    '{ "id": ' + $action[0] + ', "name": "' + $action[1] + '", "mode": "press", "steps": [ { "kind": "setting", "row": "recorded_partner_robot", "value": "' + $action[2] + '" } ] }'
}
[IO.File]::WriteAllText(
    (Join-Path $data 'custom_actions.json'), '{ "version": 1, "actions": [ ' + ($actions -join ', ') + ' ] }'
)

$arguments = @{
    Script = (Join-Path $PSScriptRoot 'recorded_partner_role.cfg'); DataFolder = $data; TimeoutSeconds = 420
}
if ($Build) { $arguments.Build = $Build }
if ($Game) { $arguments.Game = $Game }
& (Join-Path $repo 'scripts/game_test.ps1') @arguments 6>&1 | ForEach-Object { Write-Host "$_" }
if ($LASTEXITCODE -ne 0) {
    Write-Host "FAIL: the game test didn't run through; user data kept in $data"
    exit 1
}

$lines = @(Get-Content -LiteralPath (Join-Path $data 'logs/console.log') -Encoding UTF8)
$partners = (Get-Matches $lines 'recorded_partner: (mp_coop_\w+ plays \w+) from') -join ', '
$starts = (Get-Matches $lines 'You play changed, so (\w+) starts again') -join ', '
$forced = (Get-Matches $lines '"in_forceuser" = "(\d)"') -join ' '
$blue = Get-Matches $lines 'p2sr_debug_drive: player 0 known 1 at (\S+ \S+)'
$orange = Get-Matches $lines 'p2sr_debug_drive: player 1 known 1 at (\S+ \S+)'
Test-Check 'each change starts the chamber again once' ($starts -eq 'mp_coop_doors, mp_coop_teambts') $starts
Test-Check 'the partner plays the other robot each time' (
    $partners -eq 'mp_coop_doors plays orange, mp_coop_doors plays blue, mp_coop_teambts plays blue, mp_coop_teambts plays orange, mp_coop_teambts plays orange'
) $partners
$menu = Get-Matches $lines 'pause menu: (closed, game running)'
Test-Check 'the pause menu and Session settings are gone after the switch' (
    $menu.Count -eq 1 -and (Get-Matches $lines 'ui probe\s+(session isn.t open)').Count -eq 1
) "$menu"
Test-Check 'the player is blue, orange, orange, blue, and blue again' ($forced -eq '0 1 1 0 0') "in_forceuser $forced"
if ($blue.Count -eq 8 -and $orange.Count -eq 8) {
    $moved = foreach ($at in 0, 2, 4, 6) {
        "$(if ($blue[$at] -ne $blue[$at + 1]) { 'blue' })$(if ($orange[$at] -ne $orange[$at + 1]) { 'orange' })"
    }
    Test-Check 'only the partner''s robot moves' (($moved -join ' ') -eq 'orange blue blue orange') ($moved -join ' ')
} else {
    Test-Check 'every position was logged' $false "$($blue.Count) blue, $($orange.Count) orange"
}

if ($failed) {
    Write-Host "user data kept in $data"
    exit 1
}
Remove-Item -LiteralPath $data -Recurse -Force -ErrorAction Continue
Write-Host 'PASS'
exit 0

#!/usr/bin/env pwsh
# Instant savestates in challenge mode: runs tests/game/cm_savestates.cfg
# through scripts/game_test.ps1 with a user data folder of its own, which
# holds a zone-only split set for Portal Gun, then checks
# the run's console.log: Run mode refuses, a load brings back the player, the
# level, the timer and the split, and nothing is stored.
# Exit code 0 when every check passed.
#
#   pwsh tests/game/cm_savestates.ps1
param(
    [string]$Build = '',
    [string]$Game = ''
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
. (Join-Path $repo 'scripts/lib/test_settings.ps1')

# the run's own user data, never the player's: the split set goes in first.
$data = Join-Path ([IO.Path]::GetTempPath()) ('p2sr-test-data-' + [guid]::NewGuid().ToString('N'))
$userSets = Join-Path $data 'triggers/user'
New-Item -ItemType Directory -Force -Path $userSets | Out-Null
Write-TestSettings $data @()
$set = @'
{
  "version": 1,
  "name": "Portal Gun zones",
  "maps": [ "sp_a1_intro3" ],
  "default_action": "split",
  "conditions": { "categories": [ "cm" ] },
  "rules": [
    { "name": "Start", "kind": "load", "action": "force_start" },
    { "name": "Portal Entry", "kind": "zone", "center": [ 94.68, 2260.19, -192.3 ], "size": [ 103.55, 70.96, 127.34 ], "angle": 0 },
    { "name": "Flags", "kind": "flags", "action": "stop" }
  ]
}
'@
[IO.File]::WriteAllText((Join-Path $userSets 'sp_a1_intro3.triggers.json'), $set)

$arguments = @{
    Script = (Join-Path $PSScriptRoot 'cm_savestates.cfg')
    DataFolder = $data
    TimeoutSeconds = 420
    InstantSavestates = $true
}
if ($Build) { $arguments.Build = $Build }
if ($Game) { $arguments.Game = $Game }
$output = & (Join-Path $repo 'scripts/game_test.ps1') @arguments 6>&1 | ForEach-Object { "$_" }
$output | ForEach-Object { Write-Host $_ }
if ($LASTEXITCODE -ne 0) {
    Write-Host "FAIL: the game test itself failed (user data kept in $data)"
    exit 1
}

$lines = @(Get-Content -LiteralPath (Join-Path $data 'logs/console.log') -Encoding UTF8)
$failed = $false
function Test-Check([string]$name, [bool]$ok, [string]$detail) {
    if ($ok) { Write-Host "ok: $name ($detail)" } else { Write-Host "FAIL: $name ($detail)"; $script:failed = $true }
}
function Get-Matches([string]$pattern) {
    return , @(
        $lines |
            ForEach-Object { [regex]::Match($_, $pattern) } |
            Where-Object Success |
            ForEach-Object { $_.Groups[1].Value }
    )
}

# four readings: at the savestate, after the split, after the load, after the split again.
$times = Get-Matches 'hud values: shown 1, time ([0-9.]+)'
$splits = Get-Matches 'hud splits: Portal Entry (\S+)'
# rounded: the same place can read -159.999985 and -160.000000.
$places = @((Get-Matches 'setpos (-?[0-9.]+)') | ForEach-Object { [Math]::Round([double]$_) })
$triggers = Get-Matches 'triggers there: (\w+)'
$loads = Get-Matches 'savestate 1 loaded in (\d+) ms'

Test-Check 'Run mode refuses' (
    (Get-Matches '(savestates is a practice tool and is off in run mode)').Count -eq 1
) 'one refusal'
Test-Check 'every load worked' ($loads.Count -eq 3) "ms: $($loads -join ', ')"
if ($times.Count -ge 4 -and $splits.Count -ge 4 -and $places.Count -ge 3 -and $triggers.Count -ge 3) {
    Test-Check 'the player came back' ($places[0] -eq $places[2] -and $places[0] -ne $places[1]) ($places -join ' ')
    Test-Check 'the level came back' (
        $triggers[0] -eq 'true' -and $triggers[1] -eq 'false' -and $triggers[2] -eq 'true'
    ) (
        $triggers -join ' '
    )
    Test-Check 'the timer came back and runs on' (
        [double]$times[2] -lt [double]$times[1] -and [double]$times[3] -gt [double]$times[2]
    ) (
        $times -join ' '
    )
    Test-Check 'the split came back and fires again' (($splits[0..3] -join ' ') -eq '-* x -* x') ($splits -join ' ')
} else {
    Test-Check 'every reading was logged' $false "$($times.Count) times, $($splits.Count) splits, $($places.Count) places, $($triggers.Count) triggers"
}
Test-Check 'nothing was stored' ((Get-Matches '(sp_a1_intro3: 0 attempts, 0 finished)').Count -ge 1) 'run history'

if ($failed) {
    Write-Host "user data kept in $data"
    exit 1
}
Remove-Item -LiteralPath $data -Recurse -Force -ErrorAction Continue
Write-Host 'PASS'
exit 0

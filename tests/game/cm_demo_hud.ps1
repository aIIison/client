#!/usr/bin/env pwsh
# A watched challenge mode demo shows the CM timer HUD like the live run
# (#530): runs tests/game/cm_demo_hud.cfg through scripts/game_test.ps1 with a
# user data folder of its own, which holds a zone-only split set for Portal
# Gun so the demo's split can be replayed, then checks the run's console.log:
# the HUD's time and split during playback match the live attempt's, a seek
# back takes the split back, 2x moves on, and nothing was saved.
# Exit code 0 when every check passed.
#
#   pwsh tests/game/cm_demo_hud.ps1
param(
    [string]$Build = '',
    [string]$Game = ''
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)

# the run's own user data, never the player's: the split set goes in first.
$data = Join-Path ([IO.Path]::GetTempPath()) ('p2sr-test-data-' + [guid]::NewGuid().ToString('N'))
$userSets = Join-Path $data 'triggers/user'
New-Item -ItemType Directory -Force -Path $userSets | Out-Null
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

$arguments = @{ Script = (Join-Path $PSScriptRoot 'cm_demo_hud.cfg'); DataFolder = $data; TimeoutSeconds = 420 }
if ($Build) { $arguments.Build = $Build }
if ($Game) { $arguments.Game = $Game }
$output = & (Join-Path $repo 'scripts/game_test.ps1') @arguments 6>&1 | ForEach-Object { "$_" }
$output | ForEach-Object { Write-Host $_ }
if ($LASTEXITCODE -ne 0) {
    Write-Host "FAIL: the game test itself failed (user data kept in $data)"
    exit 1
}

$console = Join-Path $data 'logs/console.log'
if (-not (Test-Path -LiteralPath $console)) {
    Write-Host "FAIL: no console.log at $console"
    exit 1
}
$lines = @(Get-Content -LiteralPath $console -Encoding UTF8)
$failed = $false
function Test-Check([string]$name, [bool]$ok, [string]$detail) {
    if ($ok) { Write-Host "ok: $name ($detail)" } else { Write-Host "FAIL: $name ($detail)"; $script:failed = $true }
}
function Get-Seconds([string]$text) {
    $parts = $text.Split(':')
    $seconds = [double]::Parse($parts[-1], [Globalization.CultureInfo]::InvariantCulture)
    if ($parts.Count -gt 1) { $seconds += 60 * [int]$parts[-2] }
    return $seconds
}

# the HUD's lines in order: the live finish first, then the five playback points.
$values = @($lines | ForEach-Object { [regex]::Match($_, '\[p2sr\] hud values: shown (\d), time ([0-9:.]+), delta (\S+), (.+?), speed') } | Where-Object Success)
$splits = @($lines | ForEach-Object { [regex]::Match($_, '\[p2sr\] hud splits: (.+)$') } | Where-Object Success)
$attempt = @($lines | ForEach-Object { [regex]::Match($_, '\[p2sr\] compare: Portal Entry ([0-9:.]+) \((\S+)\)') } | Where-Object Success)
$watched = $lines | ForEach-Object { [regex]::Match($_, '\[p2sr\] demo: sp_a1_intro3 shows its run: (\d+) splits, final ([0-9:.]+)') } | Where-Object Success | Select-Object -Last 1
$layout = $lines | ForEach-Object { [regex]::Match($_, '\[p2sr\] hud layout: (\S+)') } | Where-Object Success | Select-Object -First 1
$history = @($lines | ForEach-Object { [regex]::Match($_, 'sp_a1_intro3: (\d+) attempts?, (\d+) finished') } | Where-Object Success)
Write-Host ('values: ' + (($values | ForEach-Object { $_.Value }) -join ' | '))
Write-Host ('splits: ' + (($splits | ForEach-Object { $_.Groups[1].Value }) -join ' | '))
Write-Host ('attempt splits: ' + (($attempt | ForEach-Object { $_.Value }) -join ' | '))

Test-Check 'the live attempt took the split and finished' ($values.Count -ge 1 -and $attempt.Count -ge 1) "$($values.Count) value lines, $($attempt.Count) split lines"
Test-Check 'the demo''s run was read with its split' ($null -ne $watched -and $watched.Groups[1].Value -eq '1') $(if ($watched) { $watched.Value } else { 'no line' })
Test-Check 'the HUD shows the challenge mode layout during playback' ($null -ne $layout -and $layout.Groups[1].Value -eq 'cm') $(if ($layout) { $layout.Value } else { 'no line' })

if ($values.Count -ge 6 -and $splits.Count -ge 5 -and $attempt.Count -ge 2 -and $watched) {
    $liveFinal = Get-Seconds $values[0].Groups[2].Value
    $liveSplit = Get-Seconds $attempt[0].Groups[1].Value
    $final = Get-Seconds $watched.Groups[2].Value
    Test-Check 'the demo''s final time is the live attempt''s' ([math]::Abs($final - $liveFinal) -lt 0.005) "live $liveFinal, demo $final"

    $early = Get-Seconds $values[1].Groups[2].Value
    Test-Check 'paused early: the time runs and the split is ahead' ($values[1].Groups[1].Value -eq '1' -and $early -lt $liveSplit -and $splits[0].Groups[1].Value -match 'Portal Entry -\*') "time $early, splits $($splits[0].Groups[1].Value)"

    $later = Get-Seconds $values[2].Groups[2].Value
    $shownSplit = Get-Seconds $attempt[1].Groups[1].Value
    Test-Check 'past the split: it shows with the live time' ($later -gt $liveSplit -and $splits[1].Groups[1].Value -match 'Portal Entry x' -and [math]::Abs($shownSplit - $liveSplit) -le 0.05) "time $later, split $shownSplit (live $liveSplit), delta $($attempt[1].Groups[2].Value), $($values[2].Groups[4].Value)"

    $rewound = Get-Seconds $values[3].Groups[2].Value
    Test-Check 'a seek back takes the split back' ($rewound -lt $later -and $splits[2].Groups[1].Value -match 'Portal Entry -') "time $rewound, splits $($splits[2].Groups[1].Value)"

    $doubled = Get-Seconds $values[4].Groups[2].Value
    Test-Check 'at 2x the time moves on' ($doubled -gt $rewound) "time $doubled after $rewound"

    $end = Get-Seconds $values[5].Groups[2].Value
    Test-Check 'at the end: the final time and the split' ([math]::Abs($end - $liveFinal) -lt 0.005 -and $splits[4].Groups[1].Value -match 'Portal Entry x') "time $end, live $liveFinal, splits $($splits[4].Groups[1].Value)"
} else {
    Test-Check 'every HUD line was logged' $false "$($values.Count) value lines, $($splits.Count) split lines, $($attempt.Count) attempt lines"
}

# the watched run was never saved: the chamber's history reads the same after it.
Test-Check 'nothing of the watched demo was saved' ($history.Count -ge 2 -and $history[0].Value -eq $history[-1].Value) (($history | ForEach-Object { $_.Value }) -join ' | ')

if ($failed) {
    Write-Host "user data kept in $data"
    exit 1
}
Remove-Item -LiteralPath $data -Recurse -Force -ErrorAction SilentlyContinue
Write-Host 'PASS'
exit 0

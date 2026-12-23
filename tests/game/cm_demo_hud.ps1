#!/usr/bin/env pwsh
# A watched challenge mode demo shows the CM timer HUD like the live run,
# its splits compared against the PB as a live attempt's are:
# runs tests/game/cm_demo_hud.cfg through scripts/game_test.ps1 with a user
# data folder of its own and Portal Gun's shipped split set, which no replay
# from positions can judge, then checks the run's console.log: the demo's
# final time and the HUD's split during playback, with its delta, match the
# live attempt's, a seek back takes the split back, 2x moves on, and nothing
# was saved.
# Exit code 0 when every check passed.
#
#   pwsh tests/game/cm_demo_hud.ps1
param(
    [string]$Build = '',
    [string]$Game = ''
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
. (Join-Path $repo 'scripts/lib/test_settings.ps1')

# the run's own user data, never the player's. the client's detail lines stay
# on through every map: a held row lets go when the level ends.
$data = Join-Path ([IO.Path]::GetTempPath()) ('p2sr-test-data-' + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Force -Path $data | Out-Null
Write-TestSettings $data "console_details = 1`n"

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

# the HUD's lines in order: the live finish first, then the four playback points.
$values = @(
    $lines |
        ForEach-Object {
            [regex]::Match($_, '\[p2sr\] hud values: shown (\d), time ([0-9:.]+), delta (\S+), (.+?), speed')
        } |
        Where-Object Success
)
$splits = @($lines | ForEach-Object { [regex]::Match($_, '\[p2sr\] hud splits: (.+)$') } | Where-Object Success)
$attempt = @(
    $lines |
        ForEach-Object { [regex]::Match($_, '\[p2sr\] compare: Portal Entry ([0-9:.]+) \((\S+)\)') } |
        Where-Object Success
)
$watched = $lines |
    ForEach-Object { [regex]::Match($_, '\[p2sr\] demo: sp_a1_intro3 shows its run: (\d+) splits, final ([0-9:.]+)') } |
    Where-Object Success |
    Select-Object -Last 1
$layout = $lines |
    ForEach-Object { [regex]::Match($_, '\[p2sr\] hud layout: (\S+)') } |
    Where-Object Success |
    Select-Object -First 1
$history = @(
    $lines |
        ForEach-Object { [regex]::Match($_, 'sp_a1_intro3: (\d+) attempts?, (\d+) finished') } |
        Where-Object Success
)
Write-Host ('values: ' + (($values | ForEach-Object { $_.Value }) -join ' | '))
Write-Host ('splits: ' + (($splits | ForEach-Object { $_.Groups[1].Value }) -join ' | '))
Write-Host ('attempt splits: ' + (($attempt | ForEach-Object { $_.Value }) -join ' | '))

Test-Check 'the live attempt took the split and finished' (
    $values.Count -ge 1 -and $attempt.Count -ge 1
) "$($values.Count) value lines, $($attempt.Count) split lines"
Test-Check 'the demo''s run was read with its split' (
    $null -ne $watched -and $watched.Groups[1].Value -eq '1'
) $(
    if ($watched) { $watched.Value } else { 'no line' }
)
Test-Check 'the HUD shows the challenge mode layout during playback' (
    $null -ne $layout -and $layout.Groups[1].Value -eq 'cm'
) $(
    if ($layout) { $layout.Value } else { 'no line' }
)

if ($values.Count -ge 5 -and $splits.Count -ge 4 -and $attempt.Count -ge 2 -and $watched) {
    $liveFinal = Get-Seconds $values[0].Groups[2].Value
    $liveSplit = Get-Seconds $attempt[0].Groups[1].Value
    $final = Get-Seconds $watched.Groups[2].Value
    Test-Check 'the demo''s final time is the live attempt''s' (
        [math]::Abs($final - $liveFinal) -lt 0.005
    ) "live $liveFinal, demo $final"

    $early = Get-Seconds $values[1].Groups[2].Value
    Test-Check 'paused early: the time runs and the split is ahead' (
        $values[1].Groups[1].Value -eq '1' -and
            $early -lt $liveSplit -and
            $splits[0].Groups[1].Value -match 'Portal Entry -'
    ) "time $early, splits $($splits[0].Groups[1].Value)"

    $later = Get-Seconds $values[2].Groups[2].Value
    $shownSplit = Get-Seconds $attempt[1].Groups[1].Value
    Test-Check 'past the split: it shows with the live time' (
        $later -gt $liveSplit -and
            $splits[1].Groups[1].Value -match 'Portal Entry x' -and
            [math]::Abs($shownSplit - $liveSplit) -le 0.05
    ) "time $later, split $shownSplit (live $liveSplit), delta $($attempt[1].Groups[2].Value), $($values[2].Groups[4].Value)"

    # the delta against the PB, the attempt before, as the live attempt had it.
    $liveDelta = $attempt[0].Groups[2].Value
    $shownDelta = $attempt[1].Groups[2].Value
    $deltasRead = $liveDelta -match '^[+-][0-9]' -and $shownDelta -match '^[+-][0-9]'
    Test-Check 'the split''s delta against the PB is the live one' (
        $deltasRead -and
            [math]::Abs((Get-Seconds $shownDelta.TrimStart('+')) - (Get-Seconds $liveDelta.TrimStart('+'))) -le 0.05
    ) "live $liveDelta, watched $shownDelta"

    $rewound = Get-Seconds $values[3].Groups[2].Value
    Test-Check 'a seek back takes the split back' (
        $rewound -lt $liveSplit -and $splits[2].Groups[1].Value -match 'Portal Entry -'
    ) "time $rewound, splits $($splits[2].Groups[1].Value)"

    $doubled = Get-Seconds $values[4].Groups[2].Value
    Test-Check 'at 2x the time moves on' ($doubled -gt $rewound) "time $doubled after $rewound"

} else {
    Test-Check 'every HUD line was logged' $false "$($values.Count) value lines, $($splits.Count) split lines, $($attempt.Count) attempt lines"
}

# the watched run was never saved: the chamber's history reads the same after it.
Test-Check 'nothing of the watched demo was saved' (
    $history.Count -ge 2 -and $history[0].Value -eq $history[-1].Value
) (
    ($history | ForEach-Object { $_.Value }) -join ' | '
)

if ($failed) {
    Write-Host "user data kept in $data"
    exit 1
}
Remove-Item -LiteralPath $data -Recurse -Force -ErrorAction Continue
Write-Host 'PASS'
exit 0

#!/usr/bin/env pwsh
# A run over several maps with the default settings counts, and one that skipped maps doesn't:
# tests/game/fullgame_chapters.cfg plays Chapter 2's eight maps through its end, then only its first and last. The first
# run has to be in the history as a PB, the second not at all. Exit code 0 when every check passed.
#
#   pwsh tests/game/fullgame_chapters.ps1
param(
    [string]$Build = '',
    [string]$Game = ''
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
. (Join-Path $repo 'scripts/lib/test_settings.ps1')

# a data folder of its own that picks the chapter. nothing else differs from a new player's settings but the
# leaderboards, which would fetch runs, and the console's details, which say why a run doesn't count.
$data = Join-Path ([IO.Path]::GetTempPath()) ('p2sr-fullgame-chapters-' + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Force -Path $data | Out-Null
Write-TestSettings $data "feature_leaderboards = 0`nconsole_details = 1`nfullgame_category = `"sp_ch2`""

$arguments = @{ Script = (Join-Path $PSScriptRoot 'fullgame_chapters.cfg'); DataFolder = $data; TimeoutSeconds = 600 }
if ($Build) { $arguments.Build = $Build }
if ($Game) { $arguments.Game = $Game }

try {
    & (Join-Path $repo 'scripts/game_test.ps1') @arguments
    if ($LASTEXITCODE -ne 0) { Write-Host 'FAIL: the game test itself failed'; exit 1 }
    $lines = @(Get-Content -LiteralPath (Join-Path $data 'logs/console.log') -Encoding UTF8)
} finally {
    Remove-Item -LiteralPath $data -Recurse -Force -ErrorAction Continue
}

# the last two times the timer showed a finished run: one each.
$timers = @($lines -match 'fullgame: Chapter 2.*, finished, ')
$whole = "$($timers | Select-Object -First 1)"
$skipping = "$($timers | Select-Object -Last 1)"
$history = "$($lines -match 'run history: ' | Select-Object -Last 1)"
$marks = @($lines -match 'is outside the rules')

$checks = [ordered]@{
    'the whole run finished with a split for each map' = $whole -match ' 8 splits, last Fizzler Intro' -and
        $whole -notmatch 'skipped a map'
    'the other finished too, and says why it does not count' = $skipping -match ' 2 splits, last Fizzler Intro' -and
        $skipping -match 'skipped a map' -and @($lines -match "This run doesn't count: it skipped a map").Count -gt 0
    'no setting marked it' = $marks.Count -eq 0
    'only the whole run is in the history, as a PB' = $history -match 'this session 1 attempt, 1 PB'
}

$failed = $false
foreach ($check in $checks.GetEnumerator()) {
    $state = if ($check.Value) { 'ok' } else { 'FAIL' }
    Write-Host "${state}: $($check.Key)"
    $failed = $failed -or -not $check.Value
}

if ($failed) {
    $timers | ForEach-Object { Write-Host $_ }
    Write-Host $history
    $marks | ForEach-Object { Write-Host $_ }
    exit 1
}

exit 0

#!/usr/bin/env pwsh
# A run over several maps with the default settings counts: tests/game/fullgame_chapters.cfg plays Chapter 2's three maps
# through its end, and the finished run has to be in the history as a PB. Exit code 0 when every check passed.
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
# leaderboards, which would fetch runs.
$data = Join-Path ([IO.Path]::GetTempPath()) ('p2sr-fullgame-chapters-' + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Force -Path $data | Out-Null
Write-TestSettings $data "feature_leaderboards = 0`nfullgame_category = `"sp_ch2`""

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

# the last status, after the run's end.
$timer = "$($lines -match 'fullgame: Chapter 2' | Select-Object -Last 1)"
$history = "$($lines -match 'run history: ' | Select-Object -Last 1)"
$marks = @($lines -match 'is outside the rules')

$checks = [ordered]@{
    'the run finished with a split for each map' = $timer -match ', finished, .* 3 splits, last Fizzler Intro'
    'no setting marked it' = $marks.Count -eq 0
    'its time is in the history, as a PB' = $history -match 'this session 1 attempt, 1 PB'
}

$failed = $false
foreach ($check in $checks.GetEnumerator()) {
    $state = if ($check.Value) { 'ok' } else { 'FAIL' }
    Write-Host "${state}: $($check.Key)"
    $failed = $failed -or -not $check.Value
}

if ($failed) {
    Write-Host $timer
    Write-Host $history
    $marks | ForEach-Object { Write-Host $_ }
    exit 1
}

exit 0

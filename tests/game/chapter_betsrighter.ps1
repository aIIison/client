#!/usr/bin/env pwsh
# Chapter setups: runs tests/game/chapter_betsrighter.cfg twice through
# scripts/game_test.ps1, each with a user data folder of its own whose
# settings.ini picks Chapter 3, once with "Chapter runs start with betsrighter"
# on and once off, and checks console.log:
# - on: the hit kills in a challenge mode attempt at the chapter's first chamber,
#   where the death reloads the level (map_loaded). in the run after it the
#   fullgame line shows the setup, and after the hit no map_loaded comes (the
#   player lived);
# - off: the same hit kills in the run too.
# Exit code 0 when every check holds.
#
#   pwsh tests/game/chapter_betsrighter.ps1
param(
    [string]$Build = '',
    [string]$Game = ''
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
. (Join-Path $repo 'scripts/lib/test_settings.ps1')

# one run: its own user data with settings.ini, the console log's lines back.
function Invoke-SetupRun([string]$Config) {
    $data = Join-Path ([IO.Path]::GetTempPath()) ('p2sr-test-data-bets-' + [guid]::NewGuid().ToString('N'))
    New-Item -ItemType Directory -Force -Path $data | Out-Null
    Write-TestSettings $data $Config
    $arguments = @{
        Script = (Join-Path $PSScriptRoot 'chapter_betsrighter.cfg'); DataFolder = $data; TimeoutSeconds = 600
    }
    if ($Build) { $arguments.Build = $Build }
    if ($Game) { $arguments.Game = $Game }
    $output = & (Join-Path $repo 'scripts/game_test.ps1') @arguments 6>&1 | ForEach-Object { "$_" }
    $output | ForEach-Object { Write-Host $_ }
    $console = Join-Path $data 'logs/console.log'
    $lines = @()
    if (Test-Path -LiteralPath $console) {
        $lines = @(Get-Content -LiteralPath $console -Encoding UTF8 | ForEach-Object { $_.Trim() })
    }
    Remove-Item -Recurse -Force -LiteralPath $data -ErrorAction Continue
    return @{ Passed = (($output | Select-Object -Last 1) -eq 'PASS'); Lines = $lines }
}

# the lines between two markers.
function Get-Between([string[]]$Lines, [string]$From, [string]$To) {
    $at = [array]::IndexOf($Lines, $From)
    $end = [array]::IndexOf($Lines, $To)
    if ($at -lt 0 -or $end -le $at) { return '' }
    return ($Lines[($at + 1)..($end - 1)] -join "`n")
}

# without the leaderboards, so nothing is fetched for the challenge mode attempt.
$settings = "feature_leaderboards = 0`nfullgame_category = `"sp_ch3`"`nfullgame_chapter_betsrighter ="
$on = Invoke-SetupRun "$settings true"
$off = Invoke-SetupRun "$settings false"

$onAttempt = Get-Between $on.Lines '[bets] attempt hit' '[bets] attempt after'
$onStatus = Get-Between $on.Lines '[bets] status' '[bets] hit'
$onHit = Get-Between $on.Lines '[bets] hit' '[bets] after'
$offHit = Get-Between $off.Lines '[bets] hit' '[bets] after'
$checks = [ordered]@{
    'on: the hit killed in challenge mode (the level reloaded)' = $onAttempt -match 'event map_loaded'
    'on: the Chapter 3 run runs with betsrighter' = $onStatus -match 'fullgame: Chapter 3: The Return \(sp_ch3\), setups betsrighter, running'
    'on: the hit killed nothing (no reload)' = $onHit -and $onHit -notmatch 'event map_loaded'
    'off: the same hit killed (the level reloaded)' = $offHit -match 'event map_loaded'
    'both game tests passed' = $on.Passed -and $off.Passed
}

$failed = $false
foreach ($check in $checks.GetEnumerator()) {
    Write-Host ('{0}: {1}' -f ($(if ($check.Value) { 'ok' } else { 'FAIL' })), $check.Key)
    $failed = $failed -or -not $check.Value
}
if ($failed) {
    Write-Host "on, attempt: $($onAttempt.Substring(0, [Math]::Min(2000, $onAttempt.Length)))"
    Write-Host "on, status: $onStatus"
    Write-Host "on, hit: $($onHit.Substring(0, [Math]::Min(2000, $onHit.Length)))"
    Write-Host "off, hit: $($offHit.Substring(0, [Math]::Min(2000, $offHit.Length)))"
    exit 1
}
exit 0

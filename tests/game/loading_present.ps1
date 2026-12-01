#!/usr/bin/env pwsh
# The loading screen covers every frame of a load (#312). Runs
# tests/game/loading_present.cfg through scripts/game_test.ps1, then reads
# each load's "[p2sr] loading: presents ..." line from the game's own log:
# every present during a load must have had the loading screen on top,
# fully opaque. Prints the presented-frame intervals of each load.
# Exit code 0 when all four loads were covered.
#
#   pwsh tests/game/loading_present.ps1
param(
    [string]$Build = '',
    [string]$Game = ''
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)

$arguments = @{ Script = (Join-Path $PSScriptRoot 'loading_present.cfg'); KeepData = $true; TimeoutSeconds = 400 }
if ($Build) { $arguments.Build = $Build }
if ($Game) { $arguments.Game = $Game }
$output = & (Join-Path $repo 'scripts/game_test.ps1') @arguments 6>&1 | ForEach-Object { "$_" }
$output | ForEach-Object { Write-Host $_ }
if ($LASTEXITCODE -ne 0) {
    Write-Host 'FAIL: the game test itself failed'
    exit 1
}

$kept = $output | ForEach-Object { [regex]::Match($_, 'user data kept in (.+)$') } | Where-Object Success | Select-Object -Last 1
$console = Join-Path $kept.Groups[1].Value.Trim() 'logs/console.log'
if (-not (Test-Path -LiteralPath $console)) {
    Write-Host "FAIL: no console.log at $console"
    exit 1
}

$pattern = 'loading: presents (\d+), (\d+) without the loading screen opaque, (\d+) off the game thread; first ([\d.-]+) ms, first covered ([\d.-]+) ms, interval avg ([\d.]+) ms max ([\d.]+) ms; own presents (\d+)'
$loads = @(Get-Content -LiteralPath $console | ForEach-Object { [regex]::Match($_, $pattern) } | Where-Object Success)
$failed = $false
if ($loads.Count -lt 4) {
    Write-Host "FAIL: expected 4 loads in console.log, found $($loads.Count)"
    exit 1
}
foreach ($load in $loads) {
    $uncovered = [int]$load.Groups[2].Value
    Write-Host ("presents {0} ({1} own), {2} uncovered, interval avg {3} ms max {4} ms" -f $load.Groups[1].Value, $load.Groups[8].Value, $uncovered, $load.Groups[6].Value, $load.Groups[7].Value)
    if ($uncovered -ne 0) { $failed = $true }
}

if ($failed) { Write-Host 'FAIL: a load presented a frame without the loading screen on top'; exit 1 }
Write-Host 'PASS'
exit 0

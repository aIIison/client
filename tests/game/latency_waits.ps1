#!/usr/bin/env pwsh
# Low latency and NVIDIA Reflex follow the game's frames: runs tests/game/latency_waits.cfg in one hidden game and fails
# when a mode's counts stand still (#2296). Without Reflex (another graphics card) its two cases are skipped.
#
#   pwsh tests/game/latency_waits.ps1
param(
    [string]$Build = '',
    [string]$Game = ''
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$folder = Join-Path ([IO.Path]::GetTempPath()) ('p2sr-test-waits-' + [guid]::NewGuid().ToString('N').Substring(0, 8))
New-Item -ItemType Directory -Force -Path $folder | Out-Null

$arguments = @{ Script = (Join-Path $PSScriptRoot 'latency_waits.cfg'); DataFolder = $folder }
if ($Build) { $arguments.Build = $Build }
if ($Game) { $arguments.Game = $Game }
& (Join-Path $repo 'scripts/game_test.ps1') @arguments | Out-Null
$passed = $LASTEXITCODE -eq 0
if (-not $passed) { Write-Host 'FAIL: the game test itself failed' }

# the counts after each "waits <mode>": the frames Low latency's pacing timed, and the driver's waits (none: -1).
$counts = [ordered]@{}
$mode = ''
foreach ($line in Get-Content -LiteralPath (Join-Path $folder 'logs/console.log')) {
    if ($line -match '^waits (\w+)') {
        $mode = $Matches[1]
        $counts[$mode] = @()
    } elseif ($mode -and $line -match '\s(\d+) frames timed') {
        $timed = [int64]$Matches[1]
        $waits = if ($line -match '\s(\d+) driver waits') { [int64]$Matches[1] } else { -1 }
        $counts[$mode] += , @($timed, $waits)
    }
}

foreach ($mode in 'low_latency', 'reflex', 'reflex_alone') {
    $seen = @($counts[$mode])
    $driver = $mode -ne 'low_latency'
    if ($driver -and -not ($seen | Where-Object { $_[1] -ge 0 })) {
        Write-Host "skipped $mode`: this graphics card has no Reflex"
        continue
    }

    $timed = if ($seen.Count -ge 2) { $seen[-1][0] - $seen[0][0] } else { 0 }
    $waits = if ($seen.Count -ge 2) { $seen[-1][1] - $seen[0][1] } else { 0 }
    $works = $timed -gt 0 -and (-not $driver -or $waits -gt 0)
    $passed = $passed -and $works
    Write-Host "$(if ($works) { 'ok' } else { 'FAIL' }) $mode`: $timed frames timed, $waits driver waits in a second"
}

if ($passed) { Remove-Item -LiteralPath $folder -Recurse -Force -ErrorAction Continue } else { Write-Host "user data kept in $folder" }
exit $(if ($passed) { 0 } else { 1 })

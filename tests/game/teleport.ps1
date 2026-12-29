#!/usr/bin/env pwsh
# The server refuses a teleport without cheats, then moves the player once cheats are on.
#   pwsh tests/game/teleport.ps1
param(
    [string]$Build = '',
    [string]$Game = ''
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
. (Join-Path $repo 'scripts/lib/test_checks.ps1')

$folder = Join-Path ([IO.Path]::GetTempPath()) ('p2sr-teleport-' + [guid]::NewGuid().ToString('N'))
$failed = $false
try {
    $arguments = @{ Script = (Join-Path $PSScriptRoot 'teleport.cfg'); DataFolder = $folder }
    if ($Build) { $arguments.Build = $Build }
    if ($Game) { $arguments.Game = $Game }
    & (Join-Path $repo 'scripts/game_test.ps1') @arguments | Out-Null
    if ($LASTEXITCODE -ne 0) { throw "The teleport run failed with exit code $LASTEXITCODE." }

    # Check both replies in order. A second move alone would hide a first one that shouldn't have worked.
    $lines = Get-Content -LiteralPath (Join-Path $folder 'logs/console.log') -Encoding UTF8
    $replies = Get-Matches $lines '^\[p2sr\] p2sr_debug_teleport(.*)$'
    Test-Check 'cheats off refuses the move' ($replies[0] -eq ' needs sv_cheats 1') "$replies"
    Test-Check 'cheats on moves the player' (
        $replies.Count -eq 2 -and $replies[1] -eq ': moved to 100.0 200.0 300.0'
    ) "$replies"

    # getpos gives eye height, which changes as the player falls.
    $position = $lines -match '^setpos ' | Select-Object -Last 1
    Test-Check 'the player reached the requested x and y' (
        $position -match '^setpos ([\d.]+) ([\d.]+) ' -and
        [Math]::Abs([double]$Matches[1] - 100) -lt 0.01 -and
        [Math]::Abs([double]$Matches[2] - 200) -lt 0.01
    ) "$position"
} finally {
    Remove-Item -LiteralPath $folder -Recurse -Force -ErrorAction Continue
}

if ($failed) { exit 1 }
Write-Host 'PASS'

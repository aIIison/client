#!/usr/bin/env pwsh
# The mouse cursor on Linux: SDL shows it and lets go of the mouse while a client screen is open, and hides it and
# holds the mouse in a level (docs/re/frontend.md, "The menu cursor"). Runs tests/game/menu_cursor.cfg through
# scripts/game_test.ps1, in a game that may hold the mouse of its own headless display. Exit code 0 when every check
# passed.
#
#   pwsh tests/game/menu_cursor.ps1
param(
    [string]$Build = '',
    [string]$Game = ''
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
. (Join-Path $repo 'scripts/lib/test_checks.ps1')
if ($env:OS -eq 'Windows_NT') { throw 'this test is for Linux: on Windows the cursor goes through the game''s input stack.' }

$arguments = @{ Script = (Join-Path $PSScriptRoot 'menu_cursor.cfg'); KeepData = $true; HoldMouse = $true }
if ($Build) { $arguments.Build = $Build }
if ($Game) { $arguments.Game = $Game }
$output = & (Join-Path $repo 'scripts/game_test.ps1') @arguments 6>&1 | ForEach-Object { "$_" }
$output | ForEach-Object { Write-Host $_ }
if ($LASTEXITCODE -ne 0) {
    Write-Host 'FAIL: the game test itself failed'
    exit 1
}
$kept = $output |
    ForEach-Object { [regex]::Match($_, 'user data kept in (.+)$') } |
    Where-Object Success |
    Select-Object -Last 1
$lines = @(Get-Content -LiteralPath (Join-Path $kept.Groups[1].Value.Trim() 'logs/console.log') -Encoding UTF8)

$failed = $false

# the cursor's line in the p2sr_status that follows a step's marker.
function Get-CursorLine([string]$step) {
    $marker = "cursor test, $step"
    $start = [array]::FindIndex($lines, [Predicate[string]] { param($line) $line.Trim() -eq $marker })
    if ($start -lt 0) { return '' }
    "$($lines[$start..($lines.Count - 1)] | Where-Object { $_ -match 'menu cursor: .*SDL' } | Select-Object -First 1)"
}

foreach ($step in 'main menu', 'pause menu', 'trigger editor', 'main menu again') {
    $line = Get-CursorLine $step
    Test-Check "$step`: the cursor shows and the mouse is free" ($line -match 'SDL: visible, mouse free') $line
}
foreach ($step in 'level', 'level again', 'after the editor') {
    $line = Get-CursorLine $step
    Test-Check "$step`: the game holds the mouse" ($line -match 'SDL: hidden, mouse held') $line
}

if ($failed) { exit 1 }

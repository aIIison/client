#!/usr/bin/env pwsh
# Voice lines on Linux: the game's MP3 decoder loads and a GLaDOS line sounds, when Steam's runtime is in front of the
# game and when p2sr starts it from the applications menu, where the client has to bring the runtime itself (#2157;
# docs/re/loader.md, "Outside of the container"). Only a system without the 32-bit libopenal.so.1 can fail the second.
# Exit code 0 when every check passed.
#
#   pwsh tests/game/voice_line.ps1
param(
    [string]$Build = '',
    [string]$Game = ''
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
. (Join-Path $repo 'scripts/lib/test_checks.ps1')
if ($env:OS -eq 'Windows_NT') { throw 'this test is for Linux: Windows has the sound library with the game.' }

$arguments = @{ Script = (Join-Path $PSScriptRoot 'voice_line.cfg'); KeepData = $true; Mixer = $true }
if ($Build) { $arguments.Build = $Build }
if ($Game) { $arguments.Game = $Game }
$failed = $false

foreach ($fromMenu in $false, $true) {
    $start = if ($fromMenu) { 'from the applications menu' } else { "in Steam's runtime" }
    $output = & (Join-Path $repo 'scripts/game_test.ps1') @arguments -FromMenu:$fromMenu 6>&1 | ForEach-Object { "$_" }
    $output | ForEach-Object { Write-Host $_ }
    Test-Check "$start`: the game test itself passes" ($LASTEXITCODE -eq 0) "exit code $LASTEXITCODE"

    $kept = $output |
        ForEach-Object { [regex]::Match($_, 'user data kept in (.+)$') } |
        Where-Object Success |
        Select-Object -Last 1
    $data = $kept.Groups[1].Value.Trim()
    # a game that never started has no console log.
    $lines = @(Get-Content -LiteralPath (Join-Path $data 'logs/console.log') -Encoding UTF8 -ErrorAction SilentlyContinue | ForEach-Object Trim)

    $refused = "$($lines -match "Can't create mixer" | Select-Object -First 1)"
    Test-Check "$start`: every sound has a mixer" ($lines -and -not $refused) $refused
    $channels = Get-Between $lines 'voice_line channels' 'voice_line end'
    Test-Check "$start`: the voice line sounds" ($channels -match 'vol\( *[1-9]\d*\).*vo/glados/p') $channels
    Remove-Item -LiteralPath $data -Recurse -Force
}

if ($failed) { exit 1 }

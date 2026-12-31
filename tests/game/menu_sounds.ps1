#!/usr/bin/env pwsh
# The menus' sounds play in the main menu and in the pause menu, and none plays on a restart by key.
# Runs tests/game/menu_sounds.cfg through scripts/game_test.ps1 with its own
# throwaway user data, then checks the run's console.log. Exit code 0 when
# every check passed.
#
#   pwsh tests/game/menu_sounds.ps1
param(
    [string]$Build = '',
    [string]$Game = ''
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
. (Join-Path $repo 'scripts/lib/test_checks.ps1')

$arguments = @{ Mixer = $true; Script = (Join-Path $PSScriptRoot 'menu_sounds.cfg'); KeepData = $true; TimeoutSeconds = 360 }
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
$console = Join-Path $kept.Groups[1].Value.Trim() 'logs/console.log'
if (-not (Test-Path -LiteralPath $console)) {
    Write-Host "FAIL: no console.log at $console"
    exit 1
}
$lines = @(Get-Content -LiteralPath $console -Encoding UTF8)

$failed = $false

# the lines from the first marker on.
function Get-LinesFrom([string]$marker) {
    $start = [array]::FindIndex($lines, [Predicate[string]] { param($line) $line.Contains($marker) })
    if ($start -lt 0) { return @() }
    @($lines[$start..($lines.Count - 1)])
}

$sounds = @($lines | Where-Object { $_ -match '^\[p2sr\] ui sound ' })
Test-Check 'the main menu''s clicks played' (
    @(
        $sounds | Where-Object { $_ -match '^\[p2sr\] ui sound (click|back): ui/menu_(accept|back)\.wav at \d\.\d\d$' }
    ).Count -ge 2
) (
    $sounds -join ' | '
)
Test-Check 'no sound was played without the engine' (
    @($sounds | Where-Object { $_ -match 'not played|held while paused' }).Count -eq 0
) (
    $sounds -join ' | '
)

$paused = Get-LinesFrom '[p2sr test] paused, a click'
$pausedSounds = @($paused | Where-Object { $_ -match '^\[p2sr\] ui sound ' })
Test-Check 'the pause menu''s click and back were asked for' (
    @($pausedSounds | Where-Object { $_ -match 'ui sound click' }).Count -ge 1 -and
        @($pausedSounds | Where-Object { $_ -match 'ui sound back' }).Count -ge 1
) (
    $pausedSounds -join ' | '
)
$listings = @($paused | Where-Object { $_ -match '^Total Channels: ' })
Test-Check 'the channels were listed twice while paused' ($listings.Count -eq 2) "$($listings.Count) listings"
$held = @($paused | Where-Object { $_ -match '^index\(.*\bui\\' })
Test-Check 'no menu sound was held while paused: each played to its end' ($held.Count -eq 0) ($held -join ' | ')
Test-Check 'the game stayed paused' (
    @($paused | Where-Object { $_ -match '^\[p2sr\] pause menu: .*, game paused' }).Count -ge 1
) 'no paused state line'

$restart = Get-LinesFrom '[p2sr test] a restart by key'
$restartSounds = @($restart | Where-Object { $_ -match '^\[p2sr\] ui sound ' })
Test-Check 'a restart by key has no sound' (
    $restart.Count -gt 0 -and $restartSounds.Count -eq 0
) (
    $restartSounds -join ' | '
)

if ($failed) { exit 1 }
Write-Host 'PASS'
exit 0

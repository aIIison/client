#!/usr/bin/env pwsh
# Pause records match the fullgame timer: runs
# tests/game/demo_pause_records.cfg through scripts/game_test.ps1 with its own
# throwaway user data, then reads the run's two demos with demo_validator
# --report: the pause on sp_a1_intro1 is untimed, the one on sp_a1_wakeup is
# timed with the ticks the timer's log line says it counted on Wakeup, and
# the report's sum of counted ticks is that number. Exit code 0 when every
# check passed.
#
#   pwsh tests/game/demo_pause_records.ps1
param(
    [string]$Build = '',
    [string]$Game = ''
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
if (-not $Build) {
    $Build = if ($IsLinux) { Join-Path $repo 'build/linux-x86' } else { Join-Path $repo 'build/vs2022-x86/Release' }
}

$arguments = @{ Script = (Join-Path $PSScriptRoot 'demo_pause_records.cfg'); KeepData = $true; Build = $Build }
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
$data = $kept.Groups[1].Value.Trim()
$lines = Get-Content -LiteralPath (Join-Path $data 'logs/console.log') -Encoding UTF8

$failed = $false
function Test-Check([string]$name, [bool]$ok, [string]$detail) {
    if ($ok) { Write-Host "ok: $name ($detail)" } else { Write-Host "FAIL: $name ($detail)"; $script:failed = $true }
}

$timed = $lines |
    ForEach-Object { [regex]::Match($_, '(\d+) paused ticks on sp_a1_wakeup are timed') } |
    Where-Object Success |
    Select-Object -Last 1
$timerTicks = if ($timed) { [int]$timed.Groups[1].Value } else { -1 }
Test-Check 'the timer counted the Wakeup pause' ($timerTicks -gt 30 -and $timerTicks -lt 60) "$timerTicks ticks"

$validator = Join-Path $Build $(if ($IsLinux) { 'demo_validator' } else { 'demo_validator.exe' })
$folder = @(Get-ChildItem -LiteralPath (Join-Path $data 'demos/fullgame/sp') -Directory -ErrorAction SilentlyContinue) |
    Select-Object -First 1
function Get-Report([string]$name) {
    $path = if ($folder) { Join-Path $folder.FullName $name } else { $name }
    @(& $validator --allow-development --report $path | ForEach-Object { "$_" })
}
$first = Get-Report '01_sp_a1_intro1.dem'
$second = Get-Report '02_sp_a1_wakeup.dem'
$firstPauses = @($first | Where-Object { $_ -match 'pause \d+ ticks paused' })
$secondPauses = @($second | Where-Object { $_ -match 'pause \d+ ticks paused' })
Test-Check 'both demos pass' (
    $first[0] -match ': PASS$' -and $second[0] -match ': PASS$'
) "$($first[0]) | $($second[0])"
Test-Check 'the ordinary pause is untimed' (
    $firstPauses.Count -eq 1 -and $firstPauses[0] -match 'untimed$'
) (
    $firstPauses -join ' | '
)
$counted = if ($secondPauses.Count -eq 1 -and $secondPauses[0] -match 'timed: (\d+) ticks counted$') {
    [int]$Matches[1]
} else {
    -2
}
Test-Check 'the Wakeup pause is timed with the timer''s ticks' ($counted -eq $timerTicks) ($secondPauses -join ' | ')
Test-Check 'the report''s sum is the timer''s' (
    @($second | Where-Object { $_ -match "pauses: 1, 1 timed, $timerTicks ticks the timer counted" }).Count -eq 1
) 'pauses line'

Remove-Item -LiteralPath $data -Recurse -Force -ErrorAction Continue
if ($failed) { exit 1 }
Write-Host 'PASS'

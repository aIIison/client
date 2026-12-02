#!/usr/bin/env pwsh
# A recorded challenge mode attempt carries its verification stamps and still
# plays in the game's own player (#583). Runs tests/game/demo_stamps.cfg
# through scripts/game_test.ps1 with its own throwaway user data, then checks
# the run's console.log. Exit code 0 when every check passed.
#
#   pwsh tests/game/demo_stamps.ps1
param(
    [string]$Build = '',
    [string]$Game = ''
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)

$arguments = @{ Script = (Join-Path $PSScriptRoot 'demo_stamps.cfg'); KeepData = $true; TimeoutSeconds = 420 }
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
$lines = Get-Content -LiteralPath $console -Encoding UTF8

$failed = $false
function Test-Check([string]$name, [bool]$ok, [string]$detail) {
    if ($ok) { Write-Host "ok: $name" } else { Write-Host "FAIL: $name ($detail)"; $script:failed = $true }
}
function Find-Lines([string]$pattern) { @($lines | Where-Object { $_ -match $pattern }) }

# p2sr_demo_verify on the attempt's demo.
$detail = (Find-Lines '^\[p2sr\] (demo verify|  )' | Select-Object -First 12) -join ' | '
Test-Check 'the verify command read the attempt''s demo' ((Find-Lines '^\[p2sr\] demo verify: .+\.dem$').Count -eq 1) $detail
Test-Check 'the checksum matches' ((Find-Lines '^\[p2sr\]   checksum: matches').Count -eq 1) $detail
Test-Check 'the client stamp is there' ((Find-Lines '^\[p2sr\]   start, tick -?\d+: p2sr_client = P2SR Client ').Count -eq 1) $detail
Test-Check 'the mode and run status are there' ((Find-Lines '^\[p2sr\]   start, tick -?\d+: p2sr_mode = ').Count -eq 1 -and (Find-Lines '^\[p2sr\]   start, tick -?\d+: p2sr_run_status = ').Count -eq 1) $detail
Test-Check 'the feature rows are there' ((Find-Lines '^\[p2sr\]   start, tick -?\d+: p2sr_feature_').Count -ge 10) $detail
Test-Check 'the setting changes during the demo are there' ((Find-Lines '^\[p2sr\]   change at tick \d+: cl_showpos = 1').Count -eq 1 -and (Find-Lines '^\[p2sr\]   change at tick \d+: cl_showpos = 0').Count -eq 1) $detail
Test-Check 'game file sums are there, relative to the game folder' ((Find-Lines '^\[p2sr\]   .*: file [0-9a-f]{8} portal2/pak01_dir\.vpk$').Count -eq 1) $detail
Test-Check 'the timer''s finish is there' ((Find-Lines '^\[p2sr\]   .*p2sr_timer = finish ').Count -eq 1) $detail
Test-Check 'the frames read to the end' ((Find-Lines 'couldn''t be read to the end').Count -eq 0) $detail
$changes = (Find-Lines '^\[p2sr\]   change at tick').Count
Test-Check 'the game''s own setting changes stay few' ($changes -le 20) "$changes change lines"

# the stamped demo in the game's own player (the cfg's expect_state checks the end).
Test-Check 'the demo played in the game''s player' ((Find-Lines '^Playing demo from ').Count -ge 1) 'no "Playing demo from" line'
Test-Check 'it played to its end' ((Find-Lines '^\[p2sr\] demo playback stopped').Count -ge 1) 'no "demo playback stopped" line'

if ($failed) { exit 1 }
Write-Host 'PASS'
exit 0

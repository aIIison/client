#!/usr/bin/env pwsh
# A recorded challenge mode attempt carries its verification data, signed in
# the moderators' Plugin Demo Data format, and still plays in the game's own
# player. Runs tests/game/demo_stamps.cfg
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
. (Join-Path $repo 'scripts/lib/test_checks.ps1')

$arguments = @{ Script = (Join-Path $PSScriptRoot 'demo_stamps.cfg'); KeepData = $true; TimeoutSeconds = 420 }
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

$lines = Get-Content -LiteralPath $console -Encoding UTF8

$failed = $false

function Find-Lines([string]$pattern) { @($lines | Where-Object { $_ -match $pattern }) }

# p2sr_demo_verify on the attempt's demo.
$detail = (Find-Lines '^\[p2sr\] (demo verify|  )' | Select-Object -First 12) -join ' | '
Test-Check 'the verify command read the attempt''s demo' (
    (Find-Lines '^\[p2sr\] demo verify: .+\.dem$').Count -eq 1
) $detail
Test-Check 'the demo is signed and follows the format' (
    (Find-Lines '^\[p2sr\]   signature: development build, client binaries [0-9a-f]{8}$').Count -eq 1 -and
        (Find-Lines '^\[p2sr\]   format: follows the Plugin Demo Data format$').Count -eq 1
) $detail
$onWindows = ($PSVersionTable.PSEdition -eq 'Desktop') -or $IsWindows
$client = if ($onWindows) { 'p2sr_core\.dll' } else { 'p2sr_core\.so' }
$engine = if ($onWindows) { 'bin/engine\.dll' } else { 'bin/linux32/engine\.so' }
Test-Check 'the loaded-plugin record lists the client and the game''s engine' (
    (Find-Lines "^\[p2sr\]   signed library: registered P2SR $client [0-9a-f]{64}$").Count -eq 1 -and
        (Find-Lines "^\[p2sr\]   signed library: first-party $engine [0-9a-f]{64}$").Count -eq 1
) $detail
Test-Check 'the client message is there' (
    (Find-Lines '^\[p2sr\]   start, tick -?\d+: client .+ \(development build\), binaries [0-9a-f]{8}$').Count -eq 1
) $detail
Test-Check 'the mode and run status are there' (
    (Find-Lines '^\[p2sr\]   start, tick -?\d+: mode ').Count -eq 1 -and
        (Find-Lines '^\[p2sr\]   start, tick -?\d+: run status ').Count -eq 1
) $detail
Test-Check 'the feature rows are there' (
    (Find-Lines '^\[p2sr\]   start, tick -?\d+: \w+ = -?\d+ (active|off|unavailable) ').Count -ge 10
) $detail
Test-Check 'the setting changes during the demo are there' (
    (Find-Lines '^\[p2sr\]   change at tick \d+: cl_showpos = 1').Count -eq 1 -and
        (Find-Lines '^\[p2sr\]   change at tick \d+: cl_showpos = 0').Count -eq 1
) $detail
Test-Check 'game file sums are there, relative to the game folder' (
    (Find-Lines '^\[p2sr\]   .*: file [0-9a-f]{8} portal2/pak01_dir\.vpk$').Count -eq 1
) $detail
Test-Check 'the look at the game files came to its end' (
    (Find-Lines '^\[p2sr\]   game files: (complete|incomplete): ').Count -eq 1
) ((Find-Lines '^\[p2sr\]   (game files: |.*: not read: )') -join ' | ')
Test-Check 'the game''s own VPK is mounted, and known' (
    (Find-Lines '^\[p2sr\]   .*: mounted archive portal2/pak01_dir\.vpk$').Count -eq 1 -and
        (Find-Lines '^\[p2sr\]   .*: VPK portal2/pak01_dir\.vpk = .*, the game''s own portal2/pak01_dir\.vpk$').Count -eq 1
) ((Find-Lines '^\[p2sr\]   .*: (mounted|VPK) ') -join ' | ')
Test-Check 'the scripts of the level''s load are there' (
    (Find-Lines '^\[p2sr\]   scripts: observed, [1-9]').Count -eq 1 -and
        (Find-Lines '^\[p2sr\]   held, .*: compile input server \d+, \d+, loading = .+\.nut, \d+ bytes, BLAKE3 [0-9a-f]{64}$').Count -ge 1
) ((Find-Lines '^\[p2sr\]   (scripts: |.*: compile input )') -join ' | ')
Test-Check 'the timer''s finish is there' ((Find-Lines '^\[p2sr\]   .*: timer finish ').Count -eq 1) $detail
Test-Check 'the frames read to the end' ((Find-Lines 'couldn''t be read to the end').Count -eq 0) $detail
# the run's finish and the recording's end are at a tick too.
$changes = (Find-Lines '^\[p2sr\]   change at tick \d+: (?!timer |finished |end )').Count
Test-Check 'the game''s own setting changes stay few' ($changes -le 20) "$changes change lines"

# the stamped demo in the game's own player (the cfg's expect_state checks the end).
Test-Check 'the demo played in the game''s player' (
    (Find-Lines '^Playing demo from ').Count -ge 1
) 'no "Playing demo from" line'
Test-Check 'it played to its end' (
    (Find-Lines '^\[p2sr\] demo playback stopped').Count -ge 1
) 'no "demo playback stopped" line'

if ($failed) { exit 1 }
Write-Host 'PASS'
exit 0

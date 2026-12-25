#!/usr/bin/env pwsh
# The recorded partner against a player that is not placed on the recording: hidden
# runs of the partner_off_recording_*.cfg scenarios. Exits 1 when a check fails.
#
#   pwsh tests/game/partner_off_recording.ps1 -Demos <folder of board_<id>.dem>
param(
    # the folder with the board demos; P2SR_TEST_DEMOS by default.
    [string]$Demos = $env:P2SR_TEST_DEMOS,
    [string]$Out = '',
    [string]$Build = '',
    [string]$Game = '',
    [switch]$RealTime
)

# The scenarios:
# The recorded partner against a player that is not placed: no test
# drive, the game's own physics, moved only by p2sr_test_teleport, so a rule
# that only works when the player repeats the recording fails here. Each
# scenario is a .cfg next to this script, run hidden through
# scripts/game_test.ps1 with a user data folder of its own that holds the
# chamber's world record board demos in demo_cache. The script then checks
# the scenario's lines in logs/console.log and exits 1 when one is missing or
# off:
# - partner_off_recording_absent.cfg: orange waits at 726 for the player's jump
#   and goes on once they are dropped through the pair;
# - partner_off_recording_in_the_way.cfg (Flings, blue): its body stands
#   against the player put on its path, never in it, goes on once the player is
#   away, then stands for the player's portals, short of the airlock;
# - partner_off_recording_no_shot.cfg (Vertical Flings, blue): it jumps on the
#   trust of a player who is in place but never shoots, is released, and stays
#   where it falls.
# The runs play one server tick a frame as fast as the computer draws
# (game_test.ps1 -Fast); -RealTime plays them at the game's own speed.
# Each run's log stays in <Out>/<scenario>.log.

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
. (Join-Path $repo 'scripts/lib/test_settings.ps1')
if (-not $Demos -or -not (Test-Path -LiteralPath $Demos)) {
    Write-Error 'no demo folder: pass -Demos or set P2SR_TEST_DEMOS' -ErrorAction Continue; exit 2
}

if (-not $Out) {
    $Out = Join-Path ([IO.Path]::GetTempPath()) ('p2sr-partner-off-recording-' + (Get-Date -Format 'yyyyMMdd-HHmmss'))
}

New-Item -ItemType Directory -Force -Path $Out | Out-Null

# each scenario's chamber's WR (as in partner_full_runs.ps1), blue's demo and orange's, and the partner's robot.
$scenarios = [ordered]@{
    absent          = @{ Boards = @('95163', '95164'); Robot = 'orange' }
    in_the_way      = @{ Boards = @('131849', '131850'); Robot = 'blue' }
    no_shot         = @{ Boards = @('95163', '95164'); Robot = 'blue' }
}

$failed = $false

# the first line at or after $from that matches: its index and match, or $null.
function Find-Line([string[]]$lines, [string]$pattern, [int]$from) {
    for ($index = [math]::Max($from, 0); $index -lt $lines.Count; $index++) {
        $match = [regex]::Match($lines[$index], $pattern)
        if ($match.Success) { return @{ Index = $index; Match = $match } }
    }
    return $null
}

function Test-Check([string]$name, [bool]$ok, [string]$detail) {
    Write-Host "  $(if ($ok) { 'pass' } else { 'FAIL' }): $name$(if ($detail) { " ($detail)" })"
    if (-not $ok) { $script:failed = $true }
}

# a player's place at each p2sr_debug_drive line from $from on.
function Get-Places([string[]]$lines, [int]$player, [int]$from) {
    for ($index = $from; $index -lt $lines.Count; $index++) {
        $place = [regex]::Match($lines[$index], "p2sr_debug_drive: player $player known 1 at (\S+) (\S+) (\S+)")
        if ($place.Success) {
            , @(
                1..3 |
                    ForEach-Object {
                        [double]::Parse($place.Groups[$_].Value, [Globalization.CultureInfo]::InvariantCulture)
                    }
            )
        }
    }
}

foreach ($scenario in $scenarios.Keys) {
    $data = Join-Path ([IO.Path]::GetTempPath()) ('p2sr-test-data-' + [guid]::NewGuid().ToString('N'))
    New-Item -ItemType Directory -Force -Path (Join-Path $data 'demo_cache') | Out-Null
    foreach ($id in $scenarios[$scenario].Boards) {
        Copy-Item -LiteralPath (Join-Path $Demos "board_$id.dem") -Destination (Join-Path $data 'demo_cache')
    }
    Write-TestSettings $data "recorded_partner_robot = `"$($scenarios[$scenario].Robot)`"`n"
    $arguments = @{
        Script = (Join-Path $PSScriptRoot "partner_off_recording_$scenario.cfg")
        DataFolder = $data
        TimeoutSeconds = 300
        Fast = -not $RealTime
    }
    if ($Build) { $arguments.Build = $Build }
    if ($Game) { $arguments.Game = $Game }
    Write-Host "== $scenario"
    & (Join-Path $repo 'scripts/game_test.ps1') @arguments 6>&1 | Out-Null
    $ran = $LASTEXITCODE -eq 0
    $console = Join-Path $data 'logs/console.log'
    $lines = if (Test-Path -LiteralPath $console) { @(Get-Content -LiteralPath $console -Encoding UTF8) } else { @() }
    $lines |
        Where-Object { $_ -match 'recorded_partner|test teleport|run finished' } |
        Set-Content -LiteralPath (Join-Path $Out "$scenario.log") -Encoding UTF8
    Test-Check 'the run ended with its script' $ran ''

    # each scenario's own checks.
    if ($scenario -eq 'in_the_way') {
        $put = Find-Line $lines 'test teleport: moved' 0
        $from = if ($put) { $put.Index } else { $lines.Count }
        $stand = Find-Line $lines 'recorded_partner: its body stands at track tick (\d+) .*: runner' $from
        Test-Check 'its body stands against the player' (
            $null -ne $stand
        ) $(
            if ($stand) { "track tick $($stand.Match.Groups[1].Value)" }
        )

        # robots are 32 wide and 72 tall; places are printed to a tenth.
        $blue = @(Get-Places $lines 0 $from)
        $orange = @(Get-Places $lines 1 $from)
        $inside = @(for ($index = 0; $index -lt [math]::Min($blue.Count, $orange.Count); $index++) {
                $apart = @(0..2 | ForEach-Object { [math]::Abs($blue[$index][$_] - $orange[$index][$_]) })
                if ($apart[0] -lt 31.9 -and $apart[1] -lt 31.9 -and $apart[2] -lt 71.9) { $index }
            })
        Test-Check 'the boxes never overlap' (
            $blue.Count -gt 0 -and $inside.Count -eq 0
        ) "$($inside.Count) of $($blue.Count) places"
        $on = if ($stand) {
            Find-Line $lines 'recorded_partner: its body goes on from track tick \d+ after (\d+) ticks \(runner\)' $stand.Index
        } else {
            $null
        }
        Test-Check 'goes on once the player is away' (
            $null -ne $on
        ) $(
            if ($on) { "after $($on.Match.Groups[1].Value) ticks" }
        )
        $portals = if ($on) { Find-Line $lines 'partner body: stands \(portals\)' $on.Index } else { $null }
        Test-Check 'then stands for the portals for good' ($null -ne $portals) ''

        # the airlock is past the pair, at 128 up.
        Test-Check 'on the floor, short of the airlock' (
            $blue.Count -gt 0 -and [math]::Abs($blue[-1][2]) -lt 1
        ) "at $($blue[-1] -join ' ')"
    } elseif ($scenario -eq 'no_shot') {
        $released = Find-Line $lines 'recorded_partner: its body is released at track tick (\d+) .*: portals' 0
        Test-Check 'released in its jump' (
            $null -ne $released
        ) $(
            if ($released) { "track tick $($released.Match.Groups[1].Value)" }
        )
        $status = @(
            $lines |
                ForEach-Object { [regex]::Match($_, 'partner body: (.+)$') } |
                Where-Object { $_.Success } |
                ForEach-Object { $_.Groups[1].Value.Trim() }
        )
        $first = [array]::IndexOf($status, 'released (portals)')
        $after = if ($first -ge 0) { @($status[$first..($status.Count - 1)] | Select-Object -Unique) } else { @() }
        Test-Check 'the status says so to the end' ($after.Count -eq 1) ($after -join ', ')
        $places = @(Get-Places $lines 0 0)
        Test-Check 'at rest where it fell' (
            $places.Count -gt 5 -and ($places[-1] -join ' ') -eq ($places[-5] -join ' ')
        ) "at $($places[-1] -join ' ')"

        # the floor it took off from is at -192.
        $under = @($places | Where-Object { $_[2] -lt -193 })
        Test-Check 'never in the floor' ($released -and $under.Count -eq 0) "$($under.Count) places"
    } else {
        $stand = Find-Line $lines 'recorded_partner: its body stands at track tick 726 \(server tick \d+\): sync' 0
        Test-Check "waits at 726 for the player's jump" ($null -ne $stand) ''
        $on = if ($stand) {
            Find-Line $lines 'recorded_partner: its body goes on from track tick 726 after (\d+) ticks \(sync\)' $stand.Index
        } else {
            $null
        }
        Test-Check 'goes on with the player' ($null -ne $on) $(if ($on) { "after $($on.Match.Groups[1].Value) ticks" })
    }
    Remove-Item -LiteralPath $data -Recurse -Force -ErrorAction Continue
}

Write-Host "logs in $Out"
if ($failed) { exit 1 }

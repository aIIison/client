#!/usr/bin/env pwsh
# The recorded partner against a player that is not placed (#1535): no test
# drive, the game's own physics, moved only by p2sr_test_teleport, so a rule
# that only works when the player repeats the recording fails here. Each
# scenario is a .cfg next to this script, run hidden through
# scripts/game_test.ps1 with a user data folder of its own that holds the
# chamber's world record board demos in demo_cache. The script then checks
# the scenario's lines in logs/console.log and exits 1 when one is missing or
# off:
# - partner_off_recording_vertical_flings.cfg: orange stands at its portal
#   hold before its shot at 864, goes on within 60 ticks of the player's trip
#   through the pair, then its body stands at the shut @exit_door (#1551); the
#   player put into the exit's box there has it catch up;
# - partner_off_recording_absent.cfg: orange stands at its first portal hold
#   (780) and goes on once the player is dropped through the pair;
# - partner_off_recording_in_the_way.cfg (Flings, blue): its body stands
#   against the player put on its path, never in it, goes on once the player is
#   away, then stands for the player's portals, short of the airlock (#1551);
# - partner_off_recording_own_bridge.cfg (Wall Block, orange): with no player
#   there its body goes over the bridge its own portals carry, then it stands
#   at its join wait for good (#1551).
# - partner_off_recording_no_shot.cfg (Vertical Flings, blue): it jumps on the
#   trust of a player who is in place but never shoots, is released, and comes
#   back to its takeoff (#1552).
# The runs play one server tick a frame as fast as the computer draws
# (game_test.ps1 -Fast); -RealTime plays them at the game's own speed.
# Each run's log stays in <Out>/<scenario>.log.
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

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
. (Join-Path $repo 'scripts/lib/test_settings.ps1')
if (-not $Demos -or -not (Test-Path -LiteralPath $Demos)) { Write-Error 'no demo folder: pass -Demos or set P2SR_TEST_DEMOS'; exit 2 }
if (-not $Out) { $Out = Join-Path ([IO.Path]::GetTempPath()) ('p2sr-partner-off-recording-' + (Get-Date -Format 'yyyyMMdd-HHmmss')) }
New-Item -ItemType Directory -Force -Path $Out | Out-Null

# each scenario's chamber's WR (as in partner_full_runs.ps1), blue's demo and orange's, and the partner's robot.
$scenarios = [ordered]@{
    vertical_flings = @{ Boards = @('95163', '95164'); Robot = 'orange' }
    absent          = @{ Boards = @('95163', '95164'); Robot = 'orange' }
    in_the_way      = @{ Boards = @('131849', '131850'); Robot = 'blue' }
    own_bridge      = @{ Boards = @('111166', '111165'); Robot = 'orange' }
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
        if ($place.Success) { , @(1..3 | ForEach-Object { [double]::Parse($place.Groups[$_].Value, [Globalization.CultureInfo]::InvariantCulture) }) }
    }
}

foreach ($scenario in $scenarios.Keys) {
    $data = Join-Path ([IO.Path]::GetTempPath()) ('p2sr-test-data-' + [guid]::NewGuid().ToString('N'))
    New-Item -ItemType Directory -Force -Path (Join-Path $data 'demo_cache') | Out-Null
    foreach ($id in $scenarios[$scenario].Boards) { Copy-Item -LiteralPath (Join-Path $Demos "board_$id.dem") -Destination (Join-Path $data 'demo_cache') }
    Write-TestSettings $data "recorded_partner_robot = `"$($scenarios[$scenario].Robot)`"`n"
    $arguments = @{ Script = (Join-Path $PSScriptRoot "partner_off_recording_$scenario.cfg"); DataFolder = $data; TimeoutSeconds = 300; Fast = -not $RealTime }
    if ($Build) { $arguments.Build = $Build }
    if ($Game) { $arguments.Game = $Game }
    Write-Host "== $scenario"
    & (Join-Path $repo 'scripts/game_test.ps1') @arguments 6>&1 | Out-Null
    $ran = $LASTEXITCODE -eq 0
    $console = Join-Path $data 'logs/console.log'
    $lines = if (Test-Path -LiteralPath $console) { @(Get-Content -LiteralPath $console -Encoding UTF8) } else { @() }
    $lines | Where-Object { $_ -match 'recorded_partner|test teleport|run finished' } | Set-Content -LiteralPath (Join-Path $Out "$scenario.log") -Encoding UTF8
    Test-Check 'the run ended with its script' $ran ''

    if ($scenario -eq 'vertical_flings') {
        $stand = Find-Line $lines 'recorded_partner: stands at track tick (\d+) \(server tick (\d+)\) for its portal hold link' 0
        while ($stand -and [int]$stand.Match.Groups[1].Value -le 793) { $stand = Find-Line $lines 'recorded_partner: stands at track tick (\d+) \(server tick (\d+)\) for its portal hold link' ($stand.Index + 1) }
        $tick = if ($stand) { [int]$stand.Match.Groups[1].Value } else { -1 }
        Test-Check 'stands at its portal hold before its shot at 864' ($tick -gt 793 -and $tick -lt 864) "track tick $tick"

        # the trip: the first jump of over 64 units between two frames once the player is at the floor portal.
        $trip = -1
        $at = $null
        foreach ($line in $lines) {
            $frame = [regex]::Match($line, 'event frame frame=\d+ .*? tick=(\d+) pos=(\S+) (\S+) (\S+)')
            if (-not $frame.Success) { continue }
            $x = [double]::Parse($frame.Groups[2].Value, [Globalization.CultureInfo]::InvariantCulture)
            $y = [double]::Parse($frame.Groups[3].Value, [Globalization.CultureInfo]::InvariantCulture)
            $z = [double]::Parse($frame.Groups[4].Value, [Globalization.CultureInfo]::InvariantCulture)
            if ($at -and [math]::Sqrt(($x - $at[0]) * ($x - $at[0]) + ($y - $at[1]) * ($y - $at[1]) + ($z - $at[2]) * ($z - $at[2])) -gt 64) { $trip = [int]$frame.Groups[1].Value; break }
            if ($at -or [math]::Abs($x - 160) + [math]::Abs($y + 96) -lt 64) { $at = @($x, $y, $z) }
        }
        Test-Check 'the player went through the floor portal' ($trip -ge 0) "server tick $trip"

        $on = if ($stand) { Find-Line $lines "recorded_partner: goes on from track tick $tick after (\d+) ticks standing" $stand.Index } else { $null }
        $goes = if ($on) { [int]$stand.Match.Groups[2].Value + [int]$on.Match.Groups[1].Value } else { -1 }
        Test-Check 'goes on within 60 ticks of the trip' ($on -and $trip -ge 0 -and $goes -ge $trip - 1 -and $goes -le $trip + 60) "server tick $goes"

        # the run's partner goes through @exit_door from 1175 on, once it opens.
        $door = if ($on) { Find-Line $lines 'recorded_partner: its body stands at track tick (\d+) \(server tick \d+\): door' $on.Index } else { $null }
        $at = if ($door) { [int]$door.Match.Groups[1].Value } else { -1 }
        Test-Check 'then its body stands at the shut @exit_door' ($at -ge 1172) "track tick $at"
        $caught = if ($door) { Find-Line $lines "recorded_partner: caught up from track tick $at to meeting point exit" $door.Index } else { $null }
        Test-Check 'the player in the exit box: caught up' ($null -ne $caught) ''
    } elseif ($scenario -eq 'in_the_way') {
        $put = Find-Line $lines 'test teleport: moved' 0
        $from = if ($put) { $put.Index } else { $lines.Count }
        $stand = Find-Line $lines 'recorded_partner: its body stands at track tick (\d+) .*: runner' $from
        Test-Check 'its body stands against the player' ($null -ne $stand) $(if ($stand) { "track tick $($stand.Match.Groups[1].Value)" })
        # robots are 32 wide and 72 tall; places are printed to a tenth.
        $blue = @(Get-Places $lines 0 $from)
        $orange = @(Get-Places $lines 1 $from)
        $inside = @(for ($index = 0; $index -lt [math]::Min($blue.Count, $orange.Count); $index++) {
                $apart = @(0..2 | ForEach-Object { [math]::Abs($blue[$index][$_] - $orange[$index][$_]) })
                if ($apart[0] -lt 31.9 -and $apart[1] -lt 31.9 -and $apart[2] -lt 71.9) { $index }
            })
        Test-Check 'the boxes never overlap' ($blue.Count -gt 0 -and $inside.Count -eq 0) "$($inside.Count) of $($blue.Count) places"
        $on = if ($stand) { Find-Line $lines 'recorded_partner: its body goes on from track tick \d+ after (\d+) ticks \(runner\)' $stand.Index } else { $null }
        Test-Check 'goes on once the player is away' ($null -ne $on) $(if ($on) { "after $($on.Match.Groups[1].Value) ticks" })
        $portals = if ($on) { Find-Line $lines 'partner body: stands \(portals\)' $on.Index } else { $null }
        Test-Check 'then stands for the portals for good' ($null -ne $portals) ''
        # the airlock is past the pair, at 128 up.
        Test-Check 'on the floor, short of the airlock' ($blue.Count -gt 0 -and [math]::Abs($blue[-1][2]) -lt 1) "at $($blue[-1] -join ' ')"
    } elseif ($scenario -eq 'own_bridge') {
        # the run's orange made the bridge's portal itself at 638 and is on it from 649 on.
        $body = Find-Line $lines 'recorded_partner: its body stands at track tick (\d+) \(server tick \d+\): (\w+)' 0
        Test-Check 'its body never stands' ($null -eq $body) $(if ($body) { "track tick $($body.Match.Groups[1].Value), $($body.Match.Groups[2].Value)" })
        $stand = Find-Line $lines 'recorded_partner: stands at track tick 901 \(server tick \d+\) for its join wait link' 0
        Test-Check 'stands at 901 for its join wait' ($null -ne $stand) ''
        $places = @(Get-Places $lines 1 0)
        Test-Check 'and stays where it stands' ($places.Count -gt 5 -and ($places[-1] -join ' ') -eq ($places[-5] -join ' ')) "at $($places[-1] -join ' ')"
    } elseif ($scenario -eq 'no_shot') {
        $released = Find-Line $lines 'recorded_partner: its body is released at track tick (\d+) .*: portals' 0
        Test-Check 'released in its jump' ($null -ne $released) $(if ($released) { "track tick $($released.Match.Groups[1].Value)" })
        $back = if ($released) { Find-Line $lines 'recorded_partner: goes back from track tick \d+ to (\d+)' $released.Index } else { $null }
        Test-Check 'back to its takeoff at 718' ($back -and $back.Match.Groups[1].Value -eq '718') $(if ($back) { "track tick $($back.Match.Groups[1].Value)" })
        $status = @($lines | ForEach-Object { [regex]::Match($_, 'partner body: (\w+)') } | Where-Object { $_.Success } | ForEach-Object { $_.Groups[1].Value })
        Test-Check 'the status says so' ($status -contains 'released' -and ($status -contains 'stands' -or $status -contains 'on')) (($status | Select-Object -Unique) -join ', ')
        # the floor it took off from is at -192.
        $under = @(Get-Places $lines 0 0 | Where-Object { $_[2] -lt -193 })
        Test-Check 'never in the floor' ($back -and $under.Count -eq 0) "$($under.Count) places"
    } else {
        $stand = Find-Line $lines 'recorded_partner: stands at track tick 780 \(server tick \d+\) for its portal hold link' 0
        Test-Check 'stands at 780 for its portal hold' ($null -ne $stand) ''
        $on = if ($stand) { Find-Line $lines 'recorded_partner: goes on from track tick 780 after (\d+) ticks standing' $stand.Index } else { $null }
        Test-Check 'goes on once the player came through' ($null -ne $on) $(if ($on) { "after $($on.Match.Groups[1].Value) ticks" })
    }
    Remove-Item -LiteralPath $data -Recurse -Force -ErrorAction SilentlyContinue
}

Write-Host "logs in $Out"
if ($failed) { exit 1 }

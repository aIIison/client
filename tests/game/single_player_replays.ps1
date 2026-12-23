#!/usr/bin/env pwsh
# Single player runs played again from their board demos (p2sr_test_drive): each one at normal speed,
# then at 10 times the speed. Prints how many ticks our finish is off the demo's length and how far the
# player was from the run at most, and exits 1 when a run didn't finish.
#
#   pwsh tests/game/single_player_replays.ps1 -Demos <folder of board_<id>.dem>
#   pwsh tests/game/single_player_replays.ps1 -Ids 151817,166711 -FpsMax 60
# The length is the demo header's, up to 4 ticks shorter than the board's time.
param(
    # the folder with the board demos; P2SR_TEST_DEMOS by default.
    [string]$Demos = $env:P2SR_TEST_DEMOS,
    # the runs to play; every single player demo of at most -LongestSeconds by default.
    [string[]]$Ids = @(),
    [int]$LongestSeconds = 100,
    # frames a second while it plays, 0 for uncapped: at 10 times the speed 60 is 10 ticks a frame.
    [int]$FpsMax = 0,
    # a file that gets every game's console lines.
    [string]$Out = '',
    [string]$Build = '',
    [string]$Game = ''
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)

if (-not $Demos -or -not (Test-Path -LiteralPath $Demos)) {
    Write-Error 'no demo folder: pass -Demos or set P2SR_TEST_DEMOS'; exit 2
}

# a demo's map and length, from its header.
function Read-DemoHeader([string]$Path) {
    $bytes = New-Object byte[] 1072
    $stream = [IO.File]::OpenRead($Path)
    try { $read = $stream.Read($bytes, 0, $bytes.Length) } finally { $stream.Dispose() }
    if ($read -lt $bytes.Length) { return $null }
    $map = [Text.Encoding]::ASCII.GetString($bytes, 536, 260).Split([char]0)[0]
    return @{
        Map     = $map
        Seconds = [BitConverter]::ToSingle($bytes, 1056)
        Ticks   = [BitConverter]::ToInt32($bytes, 1060)
    }
}

# the runs to play.
$runs = foreach ($file in Get-ChildItem -LiteralPath $Demos -Filter 'board_*.dem') {
    $id = $file.BaseName -replace '^board_', ''
    $header = Read-DemoHeader $file.FullName
    if (-not $header -or $header.Map -notlike 'sp_*') { continue }
    if ($Ids.Count -gt 0) { if ($Ids -notcontains $id) { continue } }
    elseif ($header.Seconds -gt $LongestSeconds) { continue }
    @{ Id = $id; Map = $header.Map; Seconds = $header.Seconds; Ticks = $header.Ticks; File = $file.FullName }
}
if (-not $runs) { Write-Error "no single player demo to play in $Demos"; exit 2 }

# one game that plays these runs; returns its console lines. a drive starts with each level start of its map.
function Read-Plays($Part) {
    $lines = @('p2sr_wait 30', 'engine_no_focus_sleep 0', "fps_max $FpsMax")
    foreach ($run in $Part) {
        # a hidden copy can run slower than the game's time.
        $seconds = [int][math]::Ceiling(1.15 * $run.Seconds) + 5
        $lines += "echo REPLAY $($run.Id) normal", 'p2sr_debug_events 1'
        $lines += "p2sr_test_drive 0 demo_cache/board_$($run.Id).dem", 'p2sr_wait_seconds 1'
        $lines += "p2sr_practice_start $($run.Map) cm", 'p2sr_wait_event level_start 180', "p2sr_wait_seconds $seconds"

        # a new session starts without sv_cheats, which the engine wants for its speed.
        $lines += "echo REPLAY $($run.Id) fast", 'sv_cheats 1', 'restart_level', 'p2sr_wait_event level_start 60'
        $lines += 'host_timescale 10', "p2sr_wait_seconds $([math]::Ceiling($seconds / 10) + 1)", 'host_timescale 1'
        $lines += 'p2sr_debug_events 0', 'p2sr_test_drive off'
    }
    $lines += 'p2sr_pass'

    $data = Join-Path ([IO.Path]::GetTempPath()) ('p2sr-test-data-' + [guid]::NewGuid().ToString('N'))
    New-Item -ItemType Directory -Force -Path (Join-Path $data 'demo_cache') | Out-Null
    try {
        $script = Join-Path $data 'single_player_replays.cfg'
        Set-Content -LiteralPath $script -Value ($lines -join "`n") -Encoding ASCII
        foreach ($run in $Part) { Copy-Item -LiteralPath $run.File -Destination (Join-Path $data 'demo_cache') }

        $arguments = @{ Script = $script; DataFolder = $data; TimeoutSeconds = 420 }
        if ($Build) { $arguments.Build = $Build }
        if ($Game) { $arguments.Game = $Game }
        & (Join-Path $repo 'scripts/game_test.ps1') @arguments 6>&1 | Out-Null

        $console = Join-Path $data 'logs/console.log'
        if ($Out) { Get-Content -LiteralPath $console -Encoding UTF8 | Add-Content -LiteralPath $Out -Encoding UTF8 }
        Get-Content -LiteralPath $console -Encoding UTF8
    } finally {
        Remove-Item -LiteralPath $data -Recurse -Force -ErrorAction Continue
    }
}

# the test mode ends a script after 300 seconds, so the runs go in as many games as they need.
$parts = [System.Collections.ArrayList]@()
$left = 0
foreach ($run in $runs) {
    $cost = 1.3 * $run.Seconds + 15
    if ($cost -gt $left) { [void]$parts.Add([System.Collections.ArrayList]@()); $left = 270 }
    [void]$parts[-1].Add($run)
    $left -= $cost
}
$log = foreach ($part in $parts) { Read-Plays $part }

# each play's finish, against the run's length in its demo.
$plays = @{}
$play = $null
foreach ($line in $log) {
    if ($line -match '^REPLAY (\d+) (\w+)') {
        $play = @{ Timer = 0; Finish = $null; Off = 0.0; Teleports = 'none' }
        $plays["$($Matches[1]) $($Matches[2])"] = $play
    }
    elseif (-not $play) { continue }
    elseif ($line -match 'event cm_timer_start tick=(\d+)') { $play.Timer = [int]$Matches[1] }

    # a run ends at the flags, or without them as the elevator leaves the level.
    elseif ($line -match 'event cm_timer_stop .*ticks=(\d+) finished=1') { $play.Finish = [int]$Matches[1] }
    elseif ($line -match 'class=portal_stats_controller input=OnLevelEnd .*tick=(\d+)') {
        $play.Finish = [int]$Matches[1] - $play.Timer
    }

    elseif ($line -match 'test_drive: player 0 at run tick \d+ \((\d+) in\) .* ([\d.]+) units off') {
        # on the first ticks our elevator is still higher than the run's.
        if ([int]$Matches[1] -ge 100) { $play.Off = [math]::Max($play.Off, [double]$Matches[2]) }
    }
    elseif ($line -match "run has ended at .* \((\d+) teleports") { $play.Teleports = $Matches[1] }
}

$failed = 0
foreach ($run in $runs) {
    foreach ($speed in 'normal', 'fast') {
        $play = $plays["$($run.Id) $speed"]
        if (-not $play) { $play = @{ Finish = $null; Off = 0.0; Teleports = 'none' } }
        if ($null -eq $play.Finish) { ++$failed }

        $off = $play.Finish - $run.Ticks
        $finish = if ($null -ne $play.Finish) { '{0:+0;-0;0} ticks off' -f $off } else { 'not finished' }
        $line = '{0,-8} {1,-22} {2,5} ticks  {3,-7} {4,-13}' -f $run.Id, $run.Map, $run.Ticks, $speed, $finish
        Write-Host "$line  at most $($play.Off) units from the run, $($play.Teleports) teleports"
    }
}
if ($failed) { Write-Host "FAIL: $failed plays didn't finish"; exit 1 }
Write-Host 'PASS'

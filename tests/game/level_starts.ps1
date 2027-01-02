#!/usr/bin/env pwsh
# When the player can go, on every challenge mode chamber (docs/re/savestates.md): hidden games go through
# the maps with +forward held. Prints per map what told it (the arrival elevator's door, the entrance
# lift's, the end of a view that held the player, or else the player's spawn) and how many ticks into the
# timer it came, then when the player first got 48 units away, which no elevator allows. Exit code 1 when
# the player couldn't move on a map.
#
#   pwsh tests/game/level_starts.ps1
#   pwsh tests/game/level_starts.ps1 -Maps sp_a1_intro3,mp_coop_doors
param(
    [string[]]$Maps = @(),
    [string]$Build = '',
    [string]$Game = ''
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)

# every chamber the client knows.
$mapTable = Get-Content -LiteralPath (Join-Path $repo 'src/data/cm_maps.h') -Raw
$chambers = [regex]::Matches($mapTable, '\{ "((?:sp|mp)_\w+)"') |
    ForEach-Object { $_.Groups[1].Value } |
    Where-Object { $Maps.Count -eq 0 -or $Maps -contains $_ }
if (-not $chambers) { Write-Error 'no such chamber' -ErrorAction Continue; exit 2 }

# one game through these maps; returns each map's console lines.
function Read-Starts([string[]]$List) {
    $lines = @('p2sr_wait 30', 'engine_no_focus_sleep 0', 'fps_max 0')
    foreach ($map in $List) {
        $lines += "echo LEVEL $map", 'p2sr_debug_events 1'
        $lines += "p2sr_practice_start $map cm", 'p2sr_wait_event level_start 180'

        # the first steps at normal speed, then 20 seconds of the game: the longest start takes about 13.
        $lines += '+forward', 'p2sr_debug_events 2', 'p2sr_wait_seconds 0.5'
        $lines += 'sv_cheats 1', 'host_timescale 10', 'p2sr_wait_seconds 2'
        $lines += 'p2sr_debug_events 0', '-forward', 'host_timescale 1'
    }
    $lines += 'p2sr_pass'

    $data = Join-Path ([IO.Path]::GetTempPath()) ('p2sr-test-data-' + [guid]::NewGuid().ToString('N'))
    New-Item -ItemType Directory -Force -Path $data | Out-Null
    try {
        $script = Join-Path $data 'level_starts.cfg'
        Set-Content -LiteralPath $script -Value ($lines -join "`n") -Encoding ASCII

        $arguments = @{ Script = $script; DataFolder = $data; TimeoutSeconds = 420 }
        if ($Build) { $arguments.Build = $Build }
        if ($Game) { $arguments.Game = $Game }
        & (Join-Path $repo 'scripts/game_test.ps1') @arguments 6>&1 | Out-Null
        if ($LASTEXITCODE -eq 3) { throw 'the build has no test mode' }

        Get-Content -LiteralPath (Join-Path $data 'logs/console.log') -Encoding UTF8
    } finally {
        Remove-Item -LiteralPath $data -Recurse -Force -ErrorAction Continue
    }
}

# the entity inputs that let a spawned player go, in any instance of the elevator or lift.
$signals = @(
    @{ Name = 'door'; Input = 'target=\S*arrival_elevator-open .*input=Trigger ' }
    @{ Name = 'lift'; Input = 'target=\S*entrance_lift_door\w+_movelinear .*input=Open ' }
    @{ Name = 'view'; Input = 'class=point_viewcontrol input=Disable ' }
)

# what the log says about each map's start.
function Get-Starts([string[]]$Log) {
    $start = $null
    foreach ($line in $Log) {
        if ($line -match '^LEVEL (\w+)') {
            if ($start) { $start }
            $start = [pscustomobject]@{
                Map    = $Matches[1]
                Timer  = $null
                Signal = ''
                Tick   = $null
                Place  = $null
                Moved  = $false
                Away   = $null
            }
            continue
        }

        # nothing after the player got away is part of the start.
        if (-not $start -or $null -ne $start.Away) { continue }

        # the timer starts again when a coop run does, before the robots drop.
        if ($line -match 'event cm_timer_start .*tick=(\d+)') { $start.Timer = [int]$Matches[1] }

        elseif ($line -match 'event player_spawn player=0.* tick=(\d+)' -and -not $start.Signal) {
            $start.Signal = 'spawn'
            $start.Tick = [int]$Matches[1]
        }

        # what held the player since the spawn.
        elseif ($line -match 'event entity_input .*tick=(\d+)' -and $start.Signal -eq 'spawn') {
            $tick = [int]$Matches[1]
            $signal = $signals | Where-Object { $line -match $_.Input } | Select-Object -First 1
            if ($signal) {
                $start.Signal = $signal.Name
                $start.Tick = $tick
            }
        }

        # how far the player got; it reads 0 0 before its spawn.
        elseif ($line -match 'event frame .*tick=(\d+) pos=(?!0\.0 0\.0 )(\S+) (\S+) ') {
            $tick = [int]$Matches[1]
            $x = [double]$Matches[2]
            $y = [double]$Matches[3]
            if (-not $start.Place) { $start.Place = @($x, $y) }

            $distance = [math]::Sqrt([math]::Pow($x - $start.Place[0], 2) + [math]::Pow($y - $start.Place[1], 2))
            if ($distance -gt 0) { $start.Moved = $true }
            if ($distance -gt 48) { $start.Away = $tick }
        }
    }
    if ($start) { $start }
}

$failed = 0
foreach ($mode in 'sp_*', 'mp_*') {
    $list = @($chambers | Where-Object { $_ -like $mode })

    # the test mode ends a script after 300 seconds.
    for ($first = 0; $first -lt $list.Count; $first += 30) {
        $part = $list[$first..([math]::Min($first + 30, $list.Count) - 1)]
        $starts = @(Get-Starts (Read-Starts $part))
        $failed += $part.Count - $starts.Count
        foreach ($start in $starts) {
            if (-not $start.Signal -or -not $start.Moved) { ++$failed }

            $signalled = if ($start.Signal) { $start.Tick - $start.Timer } else { 'never' }
            $away = if ($null -ne $start.Away) { $start.Away - $start.Timer } else { 'never' }
            Write-Host ('{0,-32} {1,-6} {2,5} ticks into the timer, away at {3,5}' -f $start.Map, $start.Signal, $signalled, $away)
        }
    }
}
if ($failed) { Write-Host "FAIL: $failed maps where the player couldn't move"; exit 1 }
Write-Host 'PASS'

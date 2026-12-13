#!/usr/bin/env pwsh
# The recorded partner on the ten coop maps with world record board demos,
# from start to finish, on each side (#1009): one hidden game per map and
# side through scripts/game_test.ps1, each with a user data folder of its own
# that holds the run's two demos in demo_cache (the board's own downloads).
# - partner orange: the test drive plays blue (player 0) from the WR's host
#   demo, the recorded partner orange from the guest's;
# - partner blue (You play: Orange): the test drive plays orange (player 1)
#   from the guest's demo, the partner blue from the host's.
# Wait for me and Skip ahead off, the defaults; no cheats, and the player
# does nothing of its own. Each run waits the WR's time and some, then reads
# the game's console.log: the chamber's finish and time, the partner's
# outcomes (landed, done for it, missed and which), the teleports among its
# placements (#1108), pull-backs and hard syncs
# (and those of 256 units or more), holds that gave up, time waited and
# skips. The table goes to the screen and to <Out>/table.md; each run's log
# stays in <Out>/<map>_<side>.log.
#
#   pwsh tests/game/partner_full_runs.ps1 -Demos <folder of board_<id>.dem>
#   pwsh tests/game/partner_full_runs.ps1 -Maps mp_coop_wall_5 -Sides orange
# -Debug also keeps the game's portal events and inputs on portals
# (p2sr_debug_events) and lists the prop_portals a second in and at the
# end; at the end also both players' places and a picture of the player's
# view (<Out>/<map>_<side>.bmp), with the whole console log
# (<map>_<side>.console.log).
param(
    # the folder with the twenty board demos; P2SR_TEST_DEMOS by default.
    [string]$Demos = $env:P2SR_TEST_DEMOS,
    [string[]]$Maps = @(),
    [ValidateSet('orange', 'blue')][string[]]$Sides = @('orange', 'blue'),
    [string]$Out = '',
    # seconds to let each run play past the level start, over the map's own
    # figure: a hidden copy can run slower than the game's time.
    [int]$Seconds = 0,
    [string]$Build = '',
    [string]$Game = '',
    [switch]$Debug
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
if (-not $Demos -or -not (Test-Path -LiteralPath $Demos)) { Write-Error 'no demo folder: pass -Demos or set P2SR_TEST_DEMOS'; exit 2 }
if (-not $Out) { $Out = Join-Path ([IO.Path]::GetTempPath()) ('p2sr-partner-runs-' + (Get-Date -Format 'yyyyMMdd-HHmmss')) }
New-Item -ItemType Directory -Force -Path $Out | Out-Null

# each map's WR: the host's (blue) and the guest's (orange) board demo, and
# how long to let it play past the level start, in seconds: the WR's time
# and room for the partner's waits.
$runs = @(
    @{ Map = 'mp_coop_doors'; Name = 'Doors'; Blue = '184545'; Orange = '184544'; Seconds = 30 }
    @{ Map = 'mp_coop_race_2'; Name = 'Buttons'; Blue = '111781'; Orange = '111780'; Seconds = 45 }
    @{ Map = 'mp_coop_laser_2'; Name = 'Lasers'; Blue = '67590'; Orange = '67591'; Seconds = 45 }
    @{ Map = 'mp_coop_laser_crusher'; Name = 'Laser Crusher'; Blue = '156180'; Orange = '156179'; Seconds = 35 }
    @{ Map = 'mp_coop_fling_3'; Name = 'Flings'; Blue = '131849'; Orange = '131850'; Seconds = 40 }
    @{ Map = 'mp_coop_infinifling_train'; Name = 'Infinifling'; Blue = '160256'; Orange = '160257'; Seconds = 40 }
    @{ Map = 'mp_coop_fling_1'; Name = 'Vertical Flings'; Blue = '95163'; Orange = '95164'; Seconds = 40 }
    @{ Map = 'mp_coop_fling_crushers'; Name = 'Fling Crushers'; Blue = '124195'; Orange = '124194'; Seconds = 40 }
    @{ Map = 'mp_coop_wall_5'; Name = 'Bridge Testing'; Blue = '129454'; Orange = '129453'; Seconds = 75 }
    @{ Map = 'mp_coop_paint_walljumps'; Name = 'Wall Repulsion'; Blue = '85066'; Orange = '85067'; Seconds = 45 }
)
if ($Maps.Count -gt 0) { $runs = @($runs | Where-Object { $Maps -contains $_.Map -or $Maps -contains $_.Name }) }

function Get-All([string[]]$lines, [string]$pattern) {
    return , @($lines | ForEach-Object { [regex]::Match($_, $pattern) } | Where-Object Success)
}
# a time as the finish line writes it (1:02.35 or 6.23) in ticks.
function ConvertTo-Ticks([string]$time) {
    $parts = $time.Split(':')
    $seconds = [double]::Parse($parts[-1], [Globalization.CultureInfo]::InvariantCulture)
    if ($parts.Count -gt 1) { $seconds += 60 * [int]$parts[0] }
    return [int][math]::Round($seconds * 60)
}

$rows = @()
foreach ($run in $runs) {
    foreach ($side in $Sides) {
        $label = "$($run.Map)_$side"
        $data = Join-Path ([IO.Path]::GetTempPath()) ('p2sr-test-data-' + [guid]::NewGuid().ToString('N'))
        New-Item -ItemType Directory -Force -Path (Join-Path $data 'demo_cache') | Out-Null
        foreach ($id in @($run.Blue, $run.Orange)) { Copy-Item -LiteralPath (Join-Path $Demos "board_$id.dem") -Destination (Join-Path $data 'demo_cache') }
        [IO.File]::WriteAllText((Join-Path $data 'config.ini'), "version = 2`nrecorded_partner_robot = `"$side`"`n")
        # the driven player is the other robot, from its own half of the run.
        $driven = if ($side -eq 'orange') { "0 demo_cache/board_$($run.Blue).dem" } else { "1 demo_cache/board_$($run.Orange).dem" }
        $script = Join-Path $data 'partner_full_run.cfg'
        $debugOn = if ($Debug) { 'p2sr_debug_events 1' } else { '' }
        $portals = if ($Debug) { 'cmd1 script {::p2sr_l<-function(p){if(p)printl("[p2sr] test: prop_portal "+p.entindex()+" at "+p.GetOrigin().ToKVString()+" facing "+p.GetAngles().ToKVString()+" team "+p.GetTeam()+" owner "+p.GetOwner())||::p2sr_l(Entities.FindByClassname(p,"prop_portal"))}} {p2sr_l(Entities.FindByClassname(null,"prop_portal"))}'+"`n"+'cmd1 script {::p2sr_g<-function(p){if(p)printl("[p2sr] test: weapon_portalgun "+p.entindex()+" owner "+p.GetOwner()+" parent "+p.GetMoveParent())||::p2sr_g(Entities.FindByClassname(p,"weapon_portalgun"))}} {p2sr_g(Entities.FindByClassname(null,"weapon_portalgun"))}' } else { '' }
        [IO.File]::WriteAllText($script, @"
+p2sr_setting_on console_details
p2sr_wait 30
engine_no_focus_sleep 0
fps_max 0
p2sr_test_drive $driven
p2sr_wait 10
p2sr_practice_partner $($run.Map)
p2sr_wait_event map_loaded 180
p2sr_wait_event level_start 60
p2sr_feature ss_fullscreen_active 0
$debugOn
$(if ($Debug) { "p2sr_wait_seconds 1`n$portals" })
p2sr_wait_seconds $(if ($Seconds -gt 0) { $Seconds } else { $run.Seconds })
$portals
$(if ($Debug) { "p2sr_debug_drive`np2sr_test_capture $label" })
p2sr_wait 2
p2sr_test_drive off
p2sr_feature recorded_partner 0
p2sr_pass
"@)
        $arguments = @{ Script = $script; DataFolder = $data; TimeoutSeconds = 300 }
        if ($Build) { $arguments.Build = $Build }
        if ($Game) { $arguments.Game = $Game }
        Write-Host "== $($run.Name), partner $side"
        & (Join-Path $repo 'scripts/game_test.ps1') @arguments 6>&1 | Out-Null
        $console = Join-Path $data 'logs/console.log'
        $lines = if (Test-Path -LiteralPath $console) { @(Get-Content -LiteralPath $console -Encoding UTF8) } else { @() }
        $lines | Where-Object { $_ -match 'recorded_partner|test_drive|run finished|opened at server tick|prop_portal|event portal_placed|p2sr_debug_drive' } | Set-Content -LiteralPath (Join-Path $Out "$label.log") -Encoding UTF8

        $plays = Get-All $lines "recorded_partner: \S+ plays \w+ from .+?'s demo .*?, its board time (\d+) ticks"
        $finish = Get-All $lines 'run finished: .+? ((?:\d+:)?\d+\.\d+),'
        $outcomes = Get-All $lines "recorded_partner: of its run's (\d+) outcomes, (\d+) happened in our game, (\d+) were done for it and (\d+) were missed"
        $pulls = Get-All $lines 'recorded_partner: pulled back (\d+) units at run tick (\d+)'
        $placed = Get-All $lines 'recorded_partner: placed (\d+) units away by a teleport at run tick (\d+)'
        $syncs = Get-All $lines 'recorded_partner: put on its run for a shot or use at run tick (\d+) \(.*?, ([\d.]+) units from where it was\)'
        $gaveUp = Get-All $lines 'recorded_partner: gives up waiting for (.+?) at run tick (\d+)'
        $waited = Get-All $lines 'recorded_partner: goes on from run tick \d+ after waiting \d+ ticks there \((\d+) in all\)'
        $skips = Get-All $lines 'recorded_partner: the other player waits at .+? ahead: it skips'
        $missed = Get-All $lines "recorded_partner: its (.+?) at run tick (\d+).*? didn't (?:happen|land) in our game, and"
        $drivePulls = Get-All $lines 'test_drive: pulled back (\d+) units at run tick (\d+)'
        $driveSyncs = Get-All $lines 'test_drive: put on its run for a shot or use at run tick'

        $wr = if ($plays.Count) { [int]$plays[-1].Groups[1].Value } else { -1 }
        $time = if ($finish.Count) { ConvertTo-Ticks $finish[-1].Groups[1].Value } else { -1 }
        $big = @($pulls | Where-Object { [int]$_.Groups[1].Value -ge 256 } | ForEach-Object { "$($_.Groups[1].Value)@$($_.Groups[2].Value)" })
        $bigSyncs = @($syncs | Where-Object { [double]$_.Groups[2].Value -ge 256 } | ForEach-Object { "$([int][double]$_.Groups[2].Value)@$($_.Groups[1].Value)" })
        $counts = if ($outcomes.Count) { $outcomes[-1] } else { $null }
        # a run without outcomes reports none.
        $none = if ($plays.Count) { '0' } else { '?' }
        $driveBig = @($drivePulls | Where-Object { [int]$_.Groups[1].Value -ge 256 } | ForEach-Object { "$($_.Groups[1].Value)@$($_.Groups[2].Value)" })
        $row = [ordered]@{
            Map       = $run.Name
            Partner   = $side
            Finished  = if ($time -ge 0) { 'yes' } else { 'no' }
            Time      = if ($time -ge 0) { "$time" } else { '-' }
            WR        = if ($wr -ge 0) { "$wr" } else { '?' }
            Outcomes  = if ($counts) { $counts.Groups[1].Value } else { $none }
            Landed    = if ($counts) { $counts.Groups[2].Value } else { $none }
            DoneForIt = if ($counts) { $counts.Groups[3].Value } else { $none }
            Missed    = if ($counts) { $counts.Groups[4].Value } else { $none }
            PullBacks = "$($pulls.Count)" + $(if ($big.Count) { " (256+: $($big -join ', '))" } else { '' })
            Teleports = "$($placed.Count)"
            HardSyncs = "$($syncs.Count)" + $(if ($bigSyncs.Count) { " (256+: $($bigSyncs -join ', '))" } else { '' })
            GaveUp    = if ($gaveUp.Count) { ($gaveUp | ForEach-Object { "$($_.Groups[1].Value)@$($_.Groups[2].Value)" }) -join ', ' } else { '0' }
            Waited    = if ($waited.Count) { $waited[-1].Groups[1].Value } else { '0' }
            Skips     = "$($skips.Count)"
            Player    = "$($drivePulls.Count) pull-backs" + $(if ($driveBig.Count) { " (256+: $($driveBig -join ', '))" } else { '' }) + ", $($driveSyncs.Count) syncs"
            Misses    = ($missed | ForEach-Object { "$($_.Groups[1].Value)@$($_.Groups[2].Value)" }) -join ', '
        }
        $rows += [pscustomobject]$row
        Write-Host (($row.GetEnumerator() | ForEach-Object { "$($_.Key) $($_.Value)" }) -join '; ')
        if ($Debug) {
            Copy-Item -Path (Join-Path $data 'logs/*.bmp') -Destination $Out -ErrorAction SilentlyContinue
            if (Test-Path -LiteralPath $console) { Copy-Item -LiteralPath $console -Destination (Join-Path $Out "$label.console.log") }
        }
        Remove-Item -LiteralPath $data -Recurse -Force -ErrorAction SilentlyContinue
    }
}

$header = '| ' + (($rows[0].PSObject.Properties.Name) -join ' | ') + ' |'
$table = @($header, ('|' + ('---|' * $rows[0].PSObject.Properties.Name.Count)))
$table += $rows | ForEach-Object { '| ' + (($_.PSObject.Properties.Value) -join ' | ') + ' |' }
$table | Set-Content -LiteralPath (Join-Path $Out 'table.md') -Encoding UTF8
$table | ForEach-Object { Write-Host $_ }
Write-Host "logs in $Out"

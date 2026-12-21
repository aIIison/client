#!/usr/bin/env pwsh
# The recorded partner on every coop challenge mode chamber, with its world record board demos,
# from start to finish, on each side (#1009): one hidden game per map and
# side through scripts/game_test.ps1, each with a user data folder of its own
# that holds the run's two demos in demo_cache (the board's own downloads).
# - partner orange: the test drive plays blue (player 0) from the WR's host
#   demo, the recorded partner orange from the guest's;
# - partner blue (You play: Orange): the test drive plays orange (player 1)
#   from the guest's demo, the partner blue from the host's.
# Partner timing Adaptive, the default; no cheats, and the player
# does nothing of its own (#1535):
# - -Drive exact (the default): the driven player plays the WR's half on its
#   own clock and never waits. Adaptive must then match the recording:
#   the run fails when the partner stood at all or finished more than
#   outcome_late (6) ticks behind the WR (the Behind column);
# - -Drive adaptive: the driven player waits where its run needed the
#   partner (p2sr_test_drive_adaptive 1), as the sweeps before #1535 did;
# - -Late <ticks>: the exact drive waits that long 30 ticks into the run, so
#   the player is late for everything by as much. The run fails when it
#   doesn't finish, the partner stood for good or an outcome was missed.
# The runs play one server tick a frame as fast as the computer draws
# (game_test.ps1 -Fast), about five times real time; -RealTime plays them at
# the game's own speed.
# The script exits 1 when a run failed. Each run waits the WR's time and some, then reads
# the game's console.log: the chamber's finish and time, the partner's
# outcomes (landed, done for it, missed and which), the teleports among its
# placements (#1108) and how far it was each tick from where it was placed
# the tick before (#1129: its own movement is off, so that is what the game
# still moved it; portals it was placed into count apart), whether the game refused to place it, links it stood at for good,
# the ticks it stood before links it went on from, catch ups, and the same placement figures for the driven
# player. The table goes to the screen and to <Out>/table.md; each run's log
# stays in <Out>/<map>_<side>.log.
#
# Fast runs go six at once (-Jobs): each frame is one tick, so a busy computer
# can't change what happens in them. They still wait while the player's own
# game or a real-time test runs (scripts/lib/game_process.ps1).
#
#   pwsh tests/game/partner_full_runs.ps1 -Demos <folder of board_<id>.dem>
#   pwsh tests/game/partner_full_runs.ps1 -Maps mp_coop_wall_5 -Sides orange
#   pwsh tests/game/partner_full_runs.ps1 -Maps mp_coop_fling_3 -Sides orange -Late 120
# -Debug also keeps the game's portal events and inputs on portals
# (p2sr_debug_events) and lists the prop_portals a second in and at the
# end; at the end also both players' places and a picture of the player's
# view (<Out>/<map>_<side>.bmp), with the whole console log
# (<map>_<side>.console.log).
param(
    # the folder with the board demos; P2SR_TEST_DEMOS by default.
    [string]$Demos = $env:P2SR_TEST_DEMOS,
    [string[]]$Maps = @(),
    [ValidateSet('orange', 'blue')][string[]]$Sides = @('orange', 'blue'),
    [string]$Out = '',
    # seconds of game time to let each run play past the level start, over the
    # map's own figure. with -RealTime seconds of real time: a hidden copy can
    # run slower than the game's time.
    [int]$Seconds = 0,
    # games at once, one map each; -RealTime runs go one by one.
    [int]$Jobs = 6,
    [string]$Build = '',
    [string]$Game = '',
    [ValidateSet('exact', 'adaptive')][string]$Drive = 'exact',
    [int]$Late = 0,
    [switch]$RealTime,
    [switch]$Debug
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
. (Join-Path $repo 'scripts/lib/test_settings.ps1')
if (-not $Demos -or -not (Test-Path -LiteralPath $Demos)) { Write-Error 'no demo folder: pass -Demos or set P2SR_TEST_DEMOS'; exit 2 }
if (-not $Out) { $Out = Join-Path ([IO.Path]::GetTempPath()) ('p2sr-partner-runs-' + (Get-Date -Format 'yyyyMMdd-HHmmss')) }
New-Item -ItemType Directory -Force -Path $Out | Out-Null

# each map's WR (preview.portal2.sr, rank 1 on 2026-12-20): the host's (blue) and the
# guest's (orange) board demo, and how long to let it play past the level start, in
# seconds: the WR's time and 25 for the partner's waits.
$runs = @(
    @{ Map = 'mp_coop_doors'; Name = 'Doors'; Blue = '184545'; Orange = '184544'; Seconds = 32 }
    @{ Map = 'mp_coop_race_2'; Name = 'Buttons'; Blue = '111781'; Orange = '111780'; Seconds = 43 }
    @{ Map = 'mp_coop_laser_2'; Name = 'Lasers'; Blue = '67590'; Orange = '67591'; Seconds = 44 }
    @{ Map = 'mp_coop_rat_maze'; Name = 'Rat Maze'; Blue = '185505'; Orange = '185504'; Seconds = 39 }
    @{ Map = 'mp_coop_laser_crusher'; Name = 'Laser Crusher'; Blue = '156180'; Orange = '156179'; Seconds = 35 }
    @{ Map = 'mp_coop_teambts'; Name = 'Behind the Scenes'; Blue = '84064'; Orange = '84065'; Seconds = 38 }
    @{ Map = 'mp_coop_fling_3'; Name = 'Flings'; Blue = '131849'; Orange = '131850'; Seconds = 38 }
    @{ Map = 'mp_coop_infinifling_train'; Name = 'Infinifling'; Blue = '160256'; Orange = '160257'; Seconds = 36 }
    @{ Map = 'mp_coop_come_along'; Name = 'Team Retrieval'; Blue = '126674'; Orange = '126673'; Seconds = 40 }
    @{ Map = 'mp_coop_fling_1'; Name = 'Vertical Flings'; Blue = '95163'; Orange = '95164'; Seconds = 39 }
    @{ Map = 'mp_coop_catapult_1'; Name = 'Catapults'; Blue = '174733'; Orange = '174734'; Seconds = 37 }
    @{ Map = 'mp_coop_multifling_1'; Name = 'Multifling'; Blue = '139389'; Orange = '139388'; Seconds = 49 }
    @{ Map = 'mp_coop_fling_crushers'; Name = 'Fling Crushers'; Blue = '124195'; Orange = '124194'; Seconds = 39 }
    @{ Map = 'mp_coop_fan'; Name = 'Industrial Fan'; Blue = '159484'; Orange = '159483'; Seconds = 44 }
    @{ Map = 'mp_coop_wall_intro'; Name = 'Cooperative Bridges'; Blue = '158705'; Orange = '158704'; Seconds = 48 }
    @{ Map = 'mp_coop_wall_2'; Name = 'Bridge Swap'; Blue = '58948'; Orange = '58947'; Seconds = 35 }
    @{ Map = 'mp_coop_catapult_wall_intro'; Name = 'Fling Block'; Blue = '144537'; Orange = '144538'; Seconds = 39 }
    @{ Map = 'mp_coop_wall_block'; Name = 'Catapult Block'; Blue = '111166'; Orange = '111165'; Seconds = 41 }
    @{ Map = 'mp_coop_catapult_2'; Name = 'Bridge Fling'; Blue = '84830'; Orange = '84831'; Seconds = 43 }
    @{ Map = 'mp_coop_turret_walls'; Name = 'Turret Walls'; Blue = '106471'; Orange = '106472'; Seconds = 45 }
    @{ Map = 'mp_coop_turret_ball'; Name = 'Turret Assassin'; Blue = '111201'; Orange = '111200'; Seconds = 43 }
    @{ Map = 'mp_coop_wall_5'; Name = 'Bridge Testing'; Blue = '129454'; Orange = '129453'; Seconds = 59 }
    @{ Map = 'mp_coop_tbeam_redirect'; Name = 'Cooperative Funnels'; Blue = '158095'; Orange = '158096'; Seconds = 37 }
    @{ Map = 'mp_coop_tbeam_drill'; Name = 'Funnel Drill'; Blue = '109592'; Orange = '109591'; Seconds = 41 }
    @{ Map = 'mp_coop_tbeam_catch_grind_1'; Name = 'Funnel Catch'; Blue = '143921'; Orange = '143923'; Seconds = 35 }
    @{ Map = 'mp_coop_tbeam_laser_1'; Name = 'Funnel Laser'; Blue = '111799'; Orange = '111800'; Seconds = 37 }
    @{ Map = 'mp_coop_tbeam_polarity'; Name = 'Cooperative Polarity'; Blue = '85113'; Orange = '85112'; Seconds = 33 }
    @{ Map = 'mp_coop_tbeam_polarity2'; Name = 'Funnel Hop'; Blue = '145642'; Orange = '145643'; Seconds = 37 }
    @{ Map = 'mp_coop_tbeam_polarity3'; Name = 'Advanced Polarity'; Blue = '160008'; Orange = '160009'; Seconds = 36 }
    @{ Map = 'mp_coop_tbeam_maze'; Name = 'Funnel Maze'; Blue = '158499'; Orange = '158500'; Seconds = 40 }
    @{ Map = 'mp_coop_tbeam_end'; Name = 'Turret Warehouse'; Blue = '184368'; Orange = '184367'; Seconds = 47 }
    @{ Map = 'mp_coop_paint_come_along'; Name = 'Repulsion Jumps'; Blue = '127362'; Orange = '127363'; Seconds = 34 }
    @{ Map = 'mp_coop_paint_redirect'; Name = 'Double Bounce'; Blue = '109520'; Orange = '109519'; Seconds = 36 }
    @{ Map = 'mp_coop_paint_bridge'; Name = 'Bridge Repulsion'; Blue = '63892'; Orange = '63893'; Seconds = 38 }
    @{ Map = 'mp_coop_paint_walljumps'; Name = 'Wall Repulsion'; Blue = '85066'; Orange = '85067'; Seconds = 43 }
    @{ Map = 'mp_coop_paint_speed_fling'; Name = 'Propulsion Crushers'; Blue = '144628'; Orange = '144627'; Seconds = 45 }
    @{ Map = 'mp_coop_paint_red_racer'; Name = 'Turret Ninja'; Blue = '97171'; Orange = '97172'; Seconds = 39 }
    @{ Map = 'mp_coop_paint_speed_catch'; Name = 'Propulsion Retrieval'; Blue = '151101'; Orange = '151102'; Seconds = 40 }
    @{ Map = 'mp_coop_paint_longjump_intro'; Name = 'Vault Entrance'; Blue = '175094'; Orange = '175095'; Seconds = 54 }
    @{ Map = 'mp_coop_separation_1'; Name = 'Separation'; Blue = '144261'; Orange = '144260'; Seconds = 54 }
    @{ Map = 'mp_coop_tripleaxis'; Name = 'Triple Axis'; Blue = '96211'; Orange = '96212'; Seconds = 45 }
    @{ Map = 'mp_coop_catapult_catch'; Name = 'Catapult Catch'; Blue = '56453'; Orange = '56452'; Seconds = 34 }
    @{ Map = 'mp_coop_2paints_1bridge'; Name = 'Bridge Gels'; Blue = '139238'; Orange = '139239'; Seconds = 47 }
    @{ Map = 'mp_coop_paint_conversion'; Name = 'Maintenance'; Blue = '171525'; Orange = '171526'; Seconds = 64 }
    @{ Map = 'mp_coop_bridge_catch'; Name = 'Bridge Catch'; Blue = '89245'; Orange = '89246'; Seconds = 45 }
    @{ Map = 'mp_coop_laser_tbeam'; Name = 'Double Lift'; Blue = '187335'; Orange = '187336'; Seconds = 36 }
    @{ Map = 'mp_coop_paint_rat_maze'; Name = 'Gel Maze'; Blue = '183767'; Orange = '183768'; Seconds = 45 }
    @{ Map = 'mp_coop_paint_crazy_box'; Name = 'Crazier Box'; Blue = '145511'; Orange = '145512'; Seconds = 49 }
)
# -File passes a list as one string (-Maps a,b).
$Maps = @($Maps | ForEach-Object { $_ -split ',' } | Where-Object { $_ })
if ($Maps.Count -gt 0) { $runs = @($runs | Where-Object { $Maps -contains $_.Map -or $Maps -contains $_.Name }) }

# several games at once: this script again, once a map, and their tables put together.
if ($Jobs -gt 1 -and $runs.Count -gt 1 -and -not $RealTime) {
    $pass = @(foreach ($name in $PSBoundParameters.Keys) {
        $value = $PSBoundParameters[$name]
        if ($name -in 'Jobs', 'Maps', 'Out') { continue }
        if ($value -is [switch]) { if ($value) { "-$name" } } else { "-$name"; '"' + ($value -join ',') + '"' }
    })
    $shell = (Get-Process -Id $PID).Path
    $started = @()
    foreach ($run in $runs) {
        while (@($started | Where-Object { -not $_.HasExited }).Count -ge $Jobs) { Start-Sleep -Milliseconds 300 }
        $arguments = @('-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', "`"$PSCommandPath`"", '-Maps', $run.Map, '-Out', "`"$(Join-Path $Out $run.Map)`"") + $pass
        $process = Start-Process -FilePath $shell -ArgumentList $arguments -PassThru -WindowStyle Hidden
        $null = $process.Handle  # or ExitCode stays empty
        $started += $process
    }
    $started | Wait-Process
    $table = @()
    foreach ($run in $runs) {
        $part = Join-Path $Out "$($run.Map)/table.md"
        if (-not (Test-Path -LiteralPath $part)) { Write-Warning "$($run.Name): no table"; continue }
        $lines = @(Get-Content -LiteralPath $part -Encoding UTF8)
        $table += if ($table.Count) { $lines | Select-Object -Skip 2 } else { $lines }
        Get-ChildItem -LiteralPath (Join-Path $Out $run.Map) -File | Where-Object Name -NE 'table.md' | Move-Item -Destination $Out -Force
        Remove-Item -LiteralPath (Join-Path $Out $run.Map) -Recurse -Force
    }
    $table | Set-Content -LiteralPath (Join-Path $Out 'table.md') -Encoding UTF8
    $table | ForEach-Object { Write-Host $_ }
    exit [int](@($started | Where-Object { $_.ExitCode -ne 0 }).Count -gt 0)
}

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
        Write-TestSettings $data "recorded_partner_robot = `"$side`"`n"
        # the driven player is the other robot, from its own half of the run.
        $slot = if ($side -eq 'orange') { 0 } else { 1 }
        $driven = "$slot demo_cache/board_$(if ($slot -eq 0) { $run.Blue } else { $run.Orange }).dem"
        $hold = if ($Late -gt 0) { "p2sr_test_drive_hold $slot 30 $Late" } else { '' }
        $seconds = $(if ($Seconds -gt 0) { $Seconds } else { $run.Seconds }) + [math]::Ceiling($Late / 60)
        $script = Join-Path $data 'partner_full_run.cfg'
        $debugOn = if ($Debug) { 'p2sr_debug_events 1' } else { '' }
        $portals = if ($Debug) { 'cmd1 script {::p2sr_l<-function(p){if(p)printl("[p2sr] test: prop_portal "+p.entindex()+" at "+p.GetOrigin().ToKVString()+" facing "+p.GetAngles().ToKVString()+" team "+p.GetTeam()+" owner "+p.GetOwner())||::p2sr_l(Entities.FindByClassname(p,"prop_portal"))}} {p2sr_l(Entities.FindByClassname(null,"prop_portal"))}'+"`n"+'cmd1 script {::p2sr_g<-function(p){if(p)printl("[p2sr] test: weapon_portalgun "+p.entindex()+" owner "+p.GetOwner()+" parent "+p.GetMoveParent())||::p2sr_g(Entities.FindByClassname(p,"weapon_portalgun"))}} {p2sr_g(Entities.FindByClassname(null,"weapon_portalgun"))}' } else { '' }
        [IO.File]::WriteAllText($script, @"
+p2sr_setting_on console_details
p2sr_wait 30
engine_no_focus_sleep 0
fps_max 0
p2sr_test_drive_adaptive $(if ($Drive -eq 'adaptive') { 1 } else { 0 })
p2sr_test_drive $driven
$hold
p2sr_wait 10
p2sr_practice_partner $($run.Map)
p2sr_wait_event map_loaded 180
p2sr_wait_event level_start 60
p2sr_feature ss_fullscreen_active 0
$debugOn
$(if ($Debug) { "p2sr_wait_seconds 1`n$portals" })
p2sr_wait_seconds $seconds
$portals
$(if ($Debug) { "p2sr_debug_drive`np2sr_test_capture $label" })
p2sr_wait 2
p2sr_test_drive off
p2sr_feature recorded_partner 0
p2sr_pass
"@)
        $arguments = @{ Script = $script; DataFolder = $data; TimeoutSeconds = 300; Fast = -not $RealTime }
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
        $placed = Get-All $lines 'recorded_partner: placed (\d+) units away by a teleport at run tick (\d+)'
        $off = Get-All $lines 'recorded_partner: off its run after each server tick: ([\d.]+) units on average over \d+ ticks, ([\d.]+) at most at run tick (\d+); (\d+) portal trips'
        $refused = Get-All $lines 'recorded_partner: the game refused to place it'
        $stood = Get-All $lines 'recorded_partner: stands at track tick (\d+) \(server tick \d+\) for its (\w+ \w+) link \((.*)\)'
        $wentOn = Get-All $lines 'recorded_partner: goes on from track tick (\d+) after (\d+) ticks standing'
        $caught = Get-All $lines 'recorded_partner: caught up from track tick (\d+)'
        # a stand it never went on from, nor caught up from: it stood for good. Not its stand
        # in the exit box when the run finished: the finish is what that stand waits for.
        $forGood = @($stood | Where-Object { $tick = $_.Groups[1].Value; -not ($wentOn | Where-Object { $_.Groups[1].Value -eq $tick }) -and -not ($caught | Where-Object { [int]$_.Groups[1].Value -ge [int]$tick }) -and -not ($finish.Count -and $_.Groups[2].Value -eq 'join wait' -and $_.Groups[3].Value -eq 'exit') })
        $missed = Get-All $lines "recorded_partner: its (.+?) at run tick (\d+).*? didn't (?:happen|land) in our game, and"
        $drivePlaced = Get-All $lines 'test_drive: placed (\d+) units away by a teleport at run tick'
        $driveOff = Get-All $lines 'test_drive: off its run after each server tick: ([\d.]+) units on average over \d+ ticks, ([\d.]+) at most'

        $wr = if ($plays.Count) { [int]$plays[-1].Groups[1].Value } else { -1 }
        $time = if ($finish.Count) { ConvertTo-Ticks $finish[-1].Groups[1].Value } else { -1 }
        $counts = if ($outcomes.Count) { $outcomes[-1] } else { $null }
        # a run without outcomes reports none.
        $none = if ($plays.Count) { '0' } else { '?' }
        $behind = if ($time -ge 0 -and $wr -ge 0) { $time - $wr } else { $null }
        $fails = @()
        if ($time -lt 0) { $fails += 'no finish' }
        if ($Late -gt 0) {
            if ($forGood.Count) { $fails += 'stood for good' }
            if ($counts -and [int]$counts.Groups[4].Value -gt 0) { $fails += 'missed' }
        } elseif ($Drive -eq 'exact') {
            if ($stood.Count) { $fails += 'stood' }
            if ($null -ne $behind -and $behind -gt 6) { $fails += 'behind' }
        }
        $row = [ordered]@{
            Map       = $run.Name
            Partner   = $side
            Result    = if ($fails.Count) { 'FAIL: ' + ($fails -join ', ') } else { 'pass' }
            Finished  = if ($time -ge 0) { 'yes' } else { 'no' }
            Time      = if ($time -ge 0) { "$time" } else { '-' }
            WR        = if ($wr -ge 0) { "$wr" } else { '?' }
            Behind    = if ($null -ne $behind) { "$behind" } else { '-' }
            Outcomes  = if ($counts) { $counts.Groups[1].Value } else { $none }
            Landed    = if ($counts) { $counts.Groups[2].Value } else { $none }
            DoneForIt = if ($counts) { $counts.Groups[3].Value } else { $none }
            Missed    = if ($counts) { $counts.Groups[4].Value } else { $none }
            Teleports = "$($placed.Count)"
            Off       = if ($off.Count) { "$($off[-1].Groups[1].Value) avg, $($off[-1].Groups[2].Value) max@$($off[-1].Groups[3].Value), $($off[-1].Groups[4].Value) portal trips" } else { '-' }
            Refused   = if ($refused.Count) { 'yes' } else { 'no' }
            Stood     = if ($forGood.Count) { ($forGood | ForEach-Object { "$($_.Groups[2].Value) $($_.Groups[3].Value)@$($_.Groups[1].Value)" }) -join ', ' } else { '0' }
            Waited    = "$(($wentOn | ForEach-Object { [int]$_.Groups[2].Value } | Measure-Object -Sum).Sum + 0)"
            CaughtUp  = "$($caught.Count)"
            Player    = "$($drivePlaced.Count) teleports" + $(if ($driveOff.Count) { ", off $($driveOff[-1].Groups[1].Value) avg, $($driveOff[-1].Groups[2].Value) max" } else { '' })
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
if (@($rows | Where-Object { $_.Result -ne 'pass' }).Count) { exit 1 }

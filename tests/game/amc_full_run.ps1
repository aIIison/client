#!/usr/bin/env pwsh
# The full run with a recorded partner, level by level: one hidden game per level and side, started through the session
# there, with the player driven on the other half of the level's run. Exits 1 when a level failed.
#
#   pwsh tests/game/amc_full_run.ps1 -Demos <partner_sets folder of a user data folder>
#   pwsh tests/game/amc_full_run.ps1 -Demos <folder> -Levels mp_coop_fan,mp_coop_fling_1 -Sides orange
#   pwsh tests/game/amc_full_run.ps1 -Demos <folder> -Late 120
#   pwsh tests/game/amc_full_run.ps1 -Demos <folder> -Death
#
# A level works when the game goes on to the next map by itself, the partner let its robot go at the level's end, and it
# did nothing that a player would notice at once (TestDrive::watch_partner): crouched in the air for more than 3 ticks
# where its run stood, took what the player holds where its run didn't, or got a hit that would kill (on Windows, until
# #2437). The result says which, on which map and at which tick of the run, for the first three; the log has them all.
# How it got there is in the table and fails nothing: a partner that waits, falls and goes back in its run is meant to.
# Nor does its full width in a door for more than 3 ticks: the Notes column has those.
# - -Late <ticks>: the driven player waits that long 30 ticks into the run, so it is late for everything by as much.
# - -Death: the driven player falls once, -DeathAt percent into the run.
# The driven player does what a person would who knows the run: it waits for the partner, gets up after a fall, takes the
# next cube when it lost its own, and goes back for what the partner still needs of it, by the rules the partner has too.
# - -Sides is the partner's robot.
# The levels, their runs and times come from src/data/partner_segments.cpp. The table goes to the screen and to
# <Out>/table.md, each game's lines to <Out>/<level>_<side>.log.
# Fast games go beside each other (-Jobs); -RealTime plays one at a time at the game's own speed.
param(
    [Parameter(Mandatory = $true)][string]$Demos,
    [string[]]$Levels = @(),
    [string[]]$Sides = @('orange', 'blue'),
    [int]$Late = 0,
    [switch]$Death,
    [int]$DeathAt = 40,
    [string]$Out = '',
    [int]$Jobs = 4,
    [string]$Build = '',
    [string]$Game = '',
    [switch]$RealTime
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
if ($Late -gt 0 -and $Death) { Write-Error '-Late or -Death, not both' -ErrorAction Continue; exit 2 }

$Demos = (Resolve-Path -LiteralPath $Demos).Path
if (-not $Out) { $Out = Join-Path ([IO.Path]::GetTempPath()) ('p2sr-amc-full-run-' + (Get-Date -Format 'yyyyMMdd-HHmmss')) }
New-Item -ItemType Directory -Force -Path $Out | Out-Null

# -- the levels --

# from another shell a list comes as one text.
$Levels = @($Levels | ForEach-Object { $_ -split ',' } | Where-Object { $_ })
$Sides = @($Sides | ForEach-Object { $_ -split ',' } | Where-Object { $_ })

# the hub's visits have no start of their own: amc_session.ps1 plays them.
$segment = '^\s*\{ "(?<map>\w+)", 0, "(?<run>\w+)", "[^"]+", "[^"]+", (?<ticks>\d+) \},'
$all = @(
    Get-Content -LiteralPath (Join-Path $repo 'src/data/partner_segments.cpp') -Encoding UTF8 |
        Where-Object { $_ -match $segment } |
        ForEach-Object { @{ Map = $Matches['map']; Run = $Matches['run']; Ticks = [int]$Matches['ticks'] } }
)
$unknown = @($Levels | Where-Object { $_ -notin $all.Map })
if ($unknown.Count) { Write-Error "no such level: $($unknown -join ', ')" -ErrorAction Continue; exit 2 }
$chosen = @($all | Where-Object { -not $Levels.Count -or $_.Map -in $Levels })

# -- several games at once: this script again, once a game, and their tables put together --

if ($Jobs -gt 1 -and -not $RealTime -and $chosen.Count * $Sides.Count -gt 1) {
    $pass = @('-Demos', "`"$Demos`"", '-Jobs', '1', '-Late', $Late)
    if ($Death) { $pass += '-Death', '-DeathAt', $DeathAt }
    if ($Build) { $pass += '-Build', "`"$((Resolve-Path -LiteralPath $Build).Path)`"" }
    if ($Game) { $pass += '-Game', "`"$Game`"" }

    $shell = (Get-Process -Id $PID).Path
    $started = @()
    foreach ($level in $chosen) {
        foreach ($side in $Sides) {
            while (@($started | Where-Object { -not $_.Process.HasExited }).Count -ge $Jobs) { Start-Sleep -Milliseconds 500 }
            $part = Join-Path $Out "$($level.Map)_$side"
            $arguments = @(
                '-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', "`"$PSCommandPath`"", '-Levels', $level.Map,
                '-Sides', $side, '-Out', "`"$part`""
            ) + $pass
            $process = Start-Process -FilePath $shell -ArgumentList $arguments -PassThru -WindowStyle Hidden
            $null = $process.Handle  # or ExitCode stays empty
            $started += @{ Process = $process; Folder = $part }
        }
    }

    $started.Process | Wait-Process
    $table = @()
    foreach ($one in $started) {
        $path = Join-Path $one.Folder 'table.md'
        if (-not (Test-Path -LiteralPath $path)) { Write-Warning "$($one.Folder): no table"; continue }
        $lines = @(Get-Content -LiteralPath $path -Encoding UTF8)
        $table += if ($table.Count) { $lines | Select-Object -Skip 2 } else { $lines }
        Get-ChildItem -LiteralPath $one.Folder -Filter '*.log' -File | Move-Item -Destination $Out -Force
        Remove-Item -LiteralPath $one.Folder -Recurse -Force
    }

    $table | Set-Content -LiteralPath (Join-Path $Out 'table.md') -Encoding UTF8
    $table | ForEach-Object { Write-Host $_ }
    exit [int](@($started | Where-Object { $_.Process.ExitCode -ne 0 }).Count -gt 0)
}

# -- one game --

# the client takes no linked folder, so each demo is a file of its own.
function Copy-Demos([string]$Data) {
    foreach ($demo in Get-ChildItem -LiteralPath $Demos -Recurse -File -Filter '*.dem') {
        $target = Join-Path (Join-Path $Data 'partner_sets') $demo.FullName.Substring($Demos.Length).TrimStart('\', '/')
        New-Item -ItemType Directory -Force -Path (Split-Path -Parent $target) | Out-Null
        try {
            New-Item -ItemType HardLink -Path $target -Target $demo.FullName | Out-Null
        } catch {
            Copy-Item -LiteralPath $demo.FullName -Destination $target
        }
    }
}

# the lines of a level's game, and whether its script ran to its end.
function Invoke-Level($level, [string]$side) {
    $data = Join-Path $Out "data_$($level.Map)_$side"
    New-Item -ItemType Directory -Force -Path $data | Out-Null
    Copy-Demos $data

    # the driven player is the other robot, and blue is the first player.
    $player = if ($side -eq 'orange') { 'blue' } else { 'orange' }
    $slot = if ($player -eq 'blue') { 0 } else { 1 }
    $trouble = if ($Late -gt 0) {
        "p2sr_test_drive_hold $slot 30 $Late"
    } elseif ($Death) {
        "p2sr_test_drive_miss $slot $([int]($DeathAt / 100 * $level.Ticks))"
    } else {
        ''
    }

    # the run's own time, a minute for the start, the waits and the exit, and the movie after the last level.
    $limit = [math]::Ceiling(($level.Ticks + $Late) / 60) + $(if ($Death -or $Late) { 180 } else { 60 })
    if ($level.Map -eq $all[-1].Map) { $limit += 120 }
    $script = Join-Path $data 'amc_full_run.cfg'
    [IO.File]::WriteAllText($script, @"
p2sr_toggle console_details
p2sr_mode practice
p2sr_wait_seconds 20
p2sr_test_drive_adaptive 1
p2sr_test_drive_recover 1
$trouble
p2sr_test_full_run $($level.Map) $player drive
p2sr_wait_event map_loaded 180
p2sr_wait_event level_start 120
p2sr_wait_event coop_level_transition $limit
echo MARK next
p2sr_test_full_run stop
p2sr_pass
"@)

    $arguments = @{ Script = $script; DataFolder = $data; TimeoutSeconds = 600; Fast = -not $RealTime }
    if ($Build) { $arguments.Build = $Build }
    if ($Game) { $arguments.Game = $Game }
    & (Join-Path $repo 'scripts/game_test.ps1') @arguments 6>&1 | Out-Null
    if ($LASTEXITCODE -eq 3) { throw 'the build has no test mode' }

    $console = Join-Path $data 'logs/console.log'
    if (Test-Path -LiteralPath $console) { Get-Content -LiteralPath $console -Encoding UTF8 | ForEach-Object { $_.TrimEnd() } }
    Remove-Item -LiteralPath $data -Recurse -Force
}

# -- what a game says --

function Get-All([string[]]$lines, [string]$pattern) {
    return , @($lines | ForEach-Object { [regex]::Match($_, $pattern) } | Where-Object Success)
}

# how often each kind came, as 'floor 2, portal 1'; '0' for never.
function Get-Counts([string[]]$kinds) {
    $counts = @($kinds | Group-Object | ForEach-Object { "$($_.Name) $($_.Count)" })
    return $(if ($counts.Count) { $counts -join ', ' } else { '0' })
}

function Get-Falls([string[]]$lines, [string]$who) {
    $falls = Get-All $lines "^\[p2sr\] ${who}: its body is released at track tick \d+ \(server tick \d+\): (\w+)"
    return Get-Counts @($falls | ForEach-Object { $_.Groups[1].Value })
}

# what the partner still stood for as the log ended, '' for nothing.
function Get-Stand([string[]]$lines) {
    $stand = ''
    foreach ($line in $lines) {
        if ($line -match '^\[p2sr\] recorded_partner: stands at track tick (\d+) .*? for its (\S+) link') {
            $stand = "$($Matches[2]) link @$($Matches[1])"
        } elseif ($line -match '^\[p2sr\] recorded_partner: its body stands at track tick (\d+) .*?: (\w+)') {
            $stand = "$($Matches[2]) @$($Matches[1])"
        } elseif ($line -match "^\[p2sr\] recorded_partner: rests at track tick (\d+) .*?: (.+)$") {
            $stand = "rests @$($Matches[1]): $($Matches[2])"
        } elseif ($line -match '^\[p2sr\] recorded_partner: (its body )?goes ') {
            $stand = ''
        }
    }
    return $stand
}

$rows = @()
foreach ($level in $chosen) {
    foreach ($side in $Sides) {
        $lines = @(Invoke-Level $level $side)
        $lines |
            Where-Object { $_ -match 'recorded_partner|test_drive|partner_session|full run from|MARK|\[p2sr\] test' } |
            Set-Content -LiteralPath (Join-Path $Out "$($level.Map)_$side.log") -Encoding UTF8

        # as far as it came.
        $played = @($lines | Where-Object { $_ -eq "[p2sr] partner_session: $($level.Map), visit 0, has its partner" }).Count -gt 0
        $over = (Get-All $lines "^\[p2sr\] recorded_partner: $($level.Map) is over at server tick").Count -gt 0
        $next = $lines -contains 'MARK next'
        $stand = Get-Stand $lines
        $result = if (-not $played) {
            'FAIL: the partner never played'
        } elseif ($next -and $over) {
            'works'
        } elseif ($next) {
            "FAIL: the partner wasn't let go"
        } elseif ($stand) {
            "FAIL: the partner stands for $stand"
        } else {
            'FAIL: no level change'
        }

        # what a player would have noticed at once.
        $faults = Get-All $lines '^\[p2sr\] test_drive: FAULT on (.+)$'
        $noticed = @($faults | Select-Object -First 3 | ForEach-Object { $_.Groups[1].Value }) -join '; '
        if ($noticed) { $result = if ($result -eq 'works') { "FAIL: $noticed" } else { "$result; $noticed" } }
        $notes = Get-All $lines '^\[p2sr\] test_drive: NOTE on \S+ at run tick (.+)$'

        $back = Get-All $lines '^\[p2sr\] recorded_partner: (gets up after its fall|goes back for (?:the runner|its lost|its own work))'
        $rows += [ordered]@{
            Level           = $level.Map -replace '^mp_coop_', ''
            Run             = $level.Run
            Partner         = $side
            Result          = $result
            'Partner fell'  = Get-Falls $lines 'recorded_partner'
            'Partner back'  = Get-Counts @($back | ForEach-Object { $_.Groups[1].Value })
            'Player fell'   = Get-Falls $lines 'test_drive'
            'Notes'         = @($notes | ForEach-Object { $_.Groups[1].Value }) -join '; '
        }
    }
}

$names = @($rows[0].Keys)
$table = @("| $($names -join ' | ') |", "|$('---|' * $names.Count)")
$table += $rows | ForEach-Object { "| $(@($_.Values) -join ' | ') |" }
$table | Set-Content -LiteralPath (Join-Path $Out 'table.md') -Encoding UTF8
$table | ForEach-Object { Write-Host $_ }
exit [int](@($rows | Where-Object { $_.Result -ne 'works' }).Count -gt 0)

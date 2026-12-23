#!/usr/bin/env pwsh
# The load rows must not change timing. Runs tests/game/fast_loads.cfg
# through scripts/game_test.ps1, which loads the same levels with the rows
# off, on and off again, then compares what the timers count in the game's
# own log: the old level's ticks from the load's start to its shutdown (the
# fullgame timer counts them), the new level's tick at level_start (where the
# fullgame timer starts counting it) and the CM timer's start relative to it.
# Exit code 0 when every load of a kind counted the same ticks.
# -Script runs another script with the same loads and switches, e.g.
# tests/game/loading_timing.cfg, the loading screen off, on and off.
#
#   pwsh tests/game/fast_loads.ps1 [-Script tests/game/loading_timing.cfg]
param(
    [string]$Build = '',
    [string]$Game = '',
    [string]$Script = ''
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)

if (-not $Script) { $Script = Join-Path $PSScriptRoot 'fast_loads.cfg' }
$arguments = @{ Script = $Script; KeepData = $true; TimeoutSeconds = 600 }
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

# every "p2sr_loads last" printed its record; the script's labels say which
# kind and switch state each one was.
$pattern = 'load (\d+) (\S+): total ([\d.-]+) ms, level_end [\d.-]+, map_loaded [\d.-]+, frames \d+, ticks (-?\d+) (-?\d+), cm_start (-?\d+), old level ticks (-?\d+) (-?\d+), load began at (-?\d+)'
$records = [ordered]@{}
foreach ($line in Get-Content -LiteralPath $console) {
    $match = [regex]::Match($line, $pattern)
    if ($match.Success) {
        $records[$match.Groups[1].Value] = $match
    }
}

# the cfg's loads in order: three changelevels (off, on, off), then three
# save loads and three CM restarts the same way.
$kinds = @('changelevel', 'changelevel', 'changelevel', 'save', 'save', 'save', 'cm', 'cm', 'cm')
$states = @('off', 'on', 'off') * 3
$timed = @($records.Values | Where-Object { $_.Value -notmatch 'unmarked' })
$failed = $false
if ($timed.Count -lt $kinds.Count) {
    Write-Host "FAIL: expected $($kinds.Count) timed loads in console.log, found $($timed.Count)"
    exit 1
}
$timed = @($timed | Select-Object -Last $kinds.Count)
for ($kind = 0; $kind -lt $kinds.Count; $kind += 3) {
    $rows = @(for ($index = $kind; $index -lt $kind + 3; ++$index) {
        $match = $timed[$index]
        $levelStart = [int]$match.Groups[5].Value
        $cm = [int]$match.Groups[6].Value
        $loadTick = [int]$match.Groups[9].Value
        [pscustomobject]@{
            Rows       = $states[$index]
            Ms         = [double]$match.Groups[3].Value
            # the old level runs on in the frames between the command and the
            # load's start: as many ticks as their time holds, 0 to 4 in the
            # hidden test copy, the same in the stock game. Only the
            # ticks after the load began are the load's.
            BeforeLoad = $loadTick - [int]$match.Groups[7].Value
            OldLevel   = [int]$match.Groups[8].Value - $loadTick
            MapLoaded  = [int]$match.Groups[4].Value
            LevelStart = $levelStart
            CmAfter    = if ($cm -ge 0) { $cm - $levelStart } else { $null }
        }
    })
    $rows |
        Format-Table @{
            n = 'load'; e = { $kinds[$kind] }
        }, Rows, Ms, BeforeLoad, OldLevel, MapLoaded, LevelStart, CmAfter -AutoSize |
        Out-String |
        Write-Host
    # a save load restores the save's tick, then runs a few ticks behind the
    # loading screen before the player gets control; how many depends on
    # real time, so it varies with the rows off too (2 to 6 ticks in a row of
    # stock loads of one save). Its restored tick is what must not change.
    $fields = if ($kinds[$kind] -eq 'save') {
        @('OldLevel', 'MapLoaded')
    } else {
        @('OldLevel', 'MapLoaded', 'LevelStart', 'CmAfter')
    }
    foreach ($field in $fields) {
        $values = @($rows | ForEach-Object { $_.$field } | Select-Object -Unique)
        if ($values.Count -gt 1) {
            Write-Host "FAIL: $($kinds[$kind]) loads counted different $field ticks: $($values -join ', ')"
            $failed = $true
        }
    }
}

if ($failed) {
    exit 1
}
Write-Host 'PASS: every load of a kind counted the same ticks with the switch off and on'
exit 0

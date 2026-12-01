#!/usr/bin/env pwsh
# The load rows must not change timing (#146). Runs tests/game/fast_loads.cfg
# through scripts/game_test.ps1, which loads the same levels with the rows
# off, on and off again, then compares what the timers count in the game's
# own log: the old level's ticks between the command and its shutdown (the
# fullgame timer counts them), the new level's tick at level_start (where the
# fullgame timer starts counting it) and the CM timer's start relative to it.
# Exit code 0 when every load of a kind counted the same ticks, apart from
# the frame a changelevel lands in (below).
#
#   pwsh tests/game/fast_loads.ps1
param(
    [string]$Build = '',
    [string]$Game = ''
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)

$arguments = @{ Script = (Join-Path $PSScriptRoot 'fast_loads.cfg'); KeepData = $true; TimeoutSeconds = 600 }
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

# every "p2sr_loads last" printed its record; the script's labels say which
# kind and switch state each one was.
$pattern = 'load (\d+) (\S+): total ([\d.-]+) ms, level_end [\d.-]+, map_loaded [\d.-]+, frames \d+, ticks (-?\d+) (-?\d+), cm_start (-?\d+), old level ticks (-?\d+) (-?\d+)'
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
# one frame of the hidden test copy, in ticks: the most a changelevel's old
# level may differ by between its loads.
$frame_ticks = 2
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
        [pscustomobject]@{
            Rows       = $states[$index]
            Ms         = [double]$match.Groups[3].Value
            OldLevel   = [int]$match.Groups[8].Value - [int]$match.Groups[7].Value
            MapLoaded  = [int]$match.Groups[4].Value
            LevelStart = $levelStart
            CmAfter    = if ($cm -ge 0) { $cm - $levelStart } else { $null }
        }
    })
    $rows | Format-Table @{ n = 'load'; e = { $kinds[$kind] } }, Rows, Ms, OldLevel, MapLoaded, LevelStart, CmAfter -AutoSize | Out-String | Write-Host
    # a save load restores the save's tick, then runs a few ticks behind the
    # loading screen before the player gets control; how many depends on
    # real time, so it varies with the rows off too (2 to 6 ticks in a row of
    # stock loads of one save). Its restored tick is what must not change.
    # a changelevel's old level runs on for the frame the command lands in,
    # which is 2 or 4 ticks depending on frame timing alone (#207: 4, 2, 2 and
    # 4, 4, 4 in two runs of the same build). Its three loads may differ by
    # that one frame; anything more is a real difference.
    $fields = if ($kinds[$kind] -eq 'save') { @('OldLevel', 'MapLoaded') } elseif ($kinds[$kind] -eq 'changelevel') { @('MapLoaded', 'LevelStart', 'CmAfter') } else { @('OldLevel', 'MapLoaded', 'LevelStart', 'CmAfter') }
    if ($kinds[$kind] -eq 'changelevel') {
        $old = @($rows | ForEach-Object { $_.OldLevel } | Measure-Object -Minimum -Maximum)
        if ($old.Maximum - $old.Minimum -gt $frame_ticks) {
            Write-Host "FAIL: $($kinds[$kind]) loads counted OldLevel ticks further apart than one frame: $(($rows | ForEach-Object { $_.OldLevel }) -join ', ')"
            $failed = $true
        }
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
Write-Host 'PASS: every load of a kind counted the same ticks with the load rows off and on'
exit 0

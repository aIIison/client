#!/usr/bin/env pwsh
# A fullgame run's time is its demos' time, recorded through
# its loads: runs
# tests/game/fullgame_demos.cfg through scripts/game_test.ps1 with its own
# throwaway user data, then checks that the run's folder holds the two maps'
# demos and that the timer's ticks equal the demos' ticks from the start rule:
# the first demo's ticks after the rule's tick, plus the second demo's. Exit
# code 0 when every check passed.
#
#   pwsh tests/game/fullgame_demos.ps1
param(
    [string]$Build = '',
    [string]$Game = ''
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
. (Join-Path $repo 'scripts/lib/build_folder.ps1')
. (Join-Path $repo 'scripts/lib/test_checks.ps1')

$arguments = @{ Script = (Join-Path $PSScriptRoot 'fullgame_demos.cfg'); KeepData = $true }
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
$data = $kept.Groups[1].Value.Trim()
$lines = Get-Content -LiteralPath (Join-Path $data 'logs/console.log') -Encoding UTF8

$failed = $false

# the run's folder and its two demos. a demo's ticks are its last packet's
# tick: the header's count (after the magic, two ints, four 260-byte strings
# and the playback time) is the same for a file the stop closed, but the
# engine writes a negative one into a file a level change closed,
# as for any recording that goes on through a load.
function Get-DemoTicks([string]$path) {
    $bytes = [IO.File]::ReadAllBytes($path)
    $offset = 1072
    $last = 0
    while ($offset + 6 -le $bytes.Length) {
        $command = $bytes[$offset]
        $tick = [BitConverter]::ToInt32($bytes, $offset + 1)
        $offset += 6
        switch ($command) {
            {
                $_ -in 1, 2
            } {
                $last = [Math]::Max($last, $tick)
                $offset += 160
                $offset += 4 + [BitConverter]::ToInt32($bytes, $offset)
            }
            3 { }
            { $_ -in 4, 6, 9 } { $offset += 4 + [BitConverter]::ToInt32($bytes, $offset) }
            { $_ -in 5, 8 } { $offset += 8 + [BitConverter]::ToInt32($bytes, $offset + 4) }
            default { return $last }
        }
    }
    $last
}
$folders = @(Get-ChildItem -LiteralPath (Join-Path $data 'demos/fullgame/sp') -Directory -ErrorAction SilentlyContinue)
$demos = if ($folders.Count -eq 1) {
    @(Get-ChildItem -LiteralPath $folders[0].FullName -Filter '*.dem' | Sort-Object Name)
} else {
    @()
}
Test-Reading 'one run folder with the two maps'' demos' (
    $demos.Count -eq 2 -and $demos[0].Name -eq '01_sp_a1_intro1.dem' -and $demos[1].Name -eq '02_sp_a1_intro2.dem'
) (
    ($demos | ForEach-Object Name) -join ', '
)
$ticks = @($demos | ForEach-Object { Get-DemoTicks $_.FullName })

# the first demo counts from its first tick (demo_start's tick), and the
# start rule fired on TeleportToView: the run holds the demo's ticks after it.
function Get-Tick([string]$pattern) {
    $match = $lines | ForEach-Object { [regex]::Match($_, $pattern) } | Where-Object Success | Select-Object -First 1
    if ($match) { [int]$match.Groups[1].Value } else { $null }
}
$demoStart = Get-Tick 'event demo_start name=.*p2sr_sp_a1_intro1_\d+ tick=(-?\d+)'
$rule = Get-Tick 'event entity_input target=camera_intro .*input=TeleportToView .*tick=(\d+)'
$timer = Get-Tick 'fullgame: .*, running, [^ ]+ \((\d+) ticks\)'
$split = Get-Tick 'fullgame: .*, last Container Ride at [^ ]+ \((\d+) ticks\)'

# the run is one recording through the load. the engine rolls it over
# into the second map's file by itself: no second record request (one
# demo_start), and the second file's first tick (the second map's level end,
# where it stopped, less its ticks) is no later than the second map's level
# start, so no tick between the maps is missing.
function Get-Ticks([string]$pattern) {
    @(
        $lines |
            ForEach-Object { [regex]::Match($_, $pattern) } |
            Where-Object Success |
            ForEach-Object { [int]$_.Groups[1].Value }
    )
}
$starts = @($lines | Where-Object { $_ -match 'event demo_start ' })
$levelStarts = Get-Ticks 'event level_start map=sp_a1_intro2 tick=(-?\d+)'
$levelEnds = Get-Ticks 'event level_end map=sp_a1_intro2 tick=(-?\d+)'
if ($ticks.Count -eq 2 -and $levelStarts.Count -ge 1 -and $levelEnds.Count -ge 1) {
    $secondFirst = $levelEnds[0] - $ticks[1]
    $gap = $secondFirst - $levelStarts[0]
    Test-Reading 'the run records through the load without a new record request' (
        $starts.Count -eq 2
    ) "$($starts.Count) demo_start lines, the run's and the reset's"
    Test-Reading 'the second map''s demo starts no later than its level start' (
        $gap -le 0
    ) "first tick $secondFirst, level start $($levelStarts[0]), gap $gap"
} else {
    Test-Reading 'the log has the second map''s level start and end' $false "demo ticks: $($ticks -join ', ')"
}

if ($ticks.Count -eq 2 -and $null -ne $demoStart -and $null -ne $rule -and $null -ne $timer -and $null -ne $split) {
    $first = $ticks[0] - ($rule - $demoStart)
    $demoTime = $first + $ticks[1]
    Test-Reading 'the first map''s split is its demo''s ticks from the start rule' (
        $split -eq $first
    ) "split $split, demo $($ticks[0]) from tick $demoStart, rule at $rule"
    Test-Reading 'the timer is the demos'' ticks from the start rule' (
        $timer -eq $demoTime
    ) "timer $timer, demos $first + $($ticks[1]) = $demoTime"
} else {
    Test-Reading 'the log has the demos'' start, the rule and the run''s time' $false "demo ticks: $($ticks -join ', '), demo start: $demoStart, rule: $rule, timer: $timer, split: $split"
}

# the cap that load_uncap lifts for a load isn't the player's setting.
$marked = @($lines | Where-Object { $_ -match 'fps_max is outside the rules' })
Test-Reading 'the load''s lifted frame cap doesn''t mark the run' ($marked.Count -eq 0) "$($marked.Count) lines"

# what a demo says of itself, line by line.
function Get-DemoReport([string]$path) {
    & $validator.FullName --allow-development --report $path 2>&1 | ForEach-Object { "$_" }
}

# each file was signed when the engine closed it, before it moved, and
# passes the moderators' checks (a development build's signature included).
$validatorFolder = if ($Build) { $Build } else { Get-BuildFolder }
$validator = @(
    Get-ChildItem -LiteralPath $validatorFolder -Filter 'demo_validator*' -File -ErrorAction SilentlyContinue |
        Where-Object { $_.Extension -in '', '.exe' }
) |
    Select-Object -First 1
if ($validator -and $demos.Count -gt 0) {
    $report = & $validator.FullName --allow-development @($demos | ForEach-Object FullName) 2>&1 |
        ForEach-Object { "$_" }
    Test-Reading 'the run''s demos pass demo_validator' (
        $LASTEXITCODE -eq 0
    ) (
        ($report | Where-Object { $_ -match '\.dem: ' } | ForEach-Object { Split-Path -Leaf $_ }) -join ', '
    )

    # the second demo has the first visit and the time played since, as its recording stops before the level does. the
    # next game resets the run: that demo has both visits, as long as the timer's split and total.
    $second = @(Get-DemoReport $demos[-1].FullName)
    $firstVisit = "1 of \d, sp_a1_intro1 \(visit 1\), split 0: $split ticks .*total $split$"
    Test-Reading 'the second demo goes on with the run' (
        @($second -match "run visit $firstVisit").Count -eq 1 -and
        @($second -match "all 1 visits $split, after them $($timer - $split): $timer ticks").Count -eq 1
    ) (($second -match 'run (visit|[0-9a-f]{32}:) ?') -join ' | ')
    Test-Reading 'the demo names the rules' (
        @($second -match 'run rule start new_game at camera_intro TeleportToView').Count -eq 1
    ) (($second -match 'run rule') -join ' | ')

    $next = Get-ChildItem -LiteralPath (Join-Path $data 'demos') -Filter 'sp_a1_intro1_*.dem' -File |
        Select-Object -Last 1
    $reset = @(if ($next) { Get-DemoReport $next.FullName })
    $lastVisit = "2 of 2, sp_a1_intro2 \(visit 1\), split 1: $($timer - $split) ticks .*total $timer$"
    Test-Reading 'the reset''s demo has the whole run' (
        @($reset -match "run visit $firstVisit").Count -eq 1 -and @($reset -match "run visit $lastVisit").Count -eq 1 -and
        @($reset -match "run state reset .* by a new game, at $timer ticks after 2 visits").Count -eq 1 -and
        @($reset -match "all 2 visits $timer, after them 0: $timer ticks").Count -eq 1
    ) (($reset -match 'run (visit|state|[0-9a-f]{32}:) ?') -join ' | ')
} else {
    Test-Reading 'demo_validator is built' $false "nothing in $validatorFolder"
}

if ($failed) { exit 1 }
Write-Host 'PASS'
exit 0

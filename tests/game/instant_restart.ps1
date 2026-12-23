#!/usr/bin/env pwsh
# Instant restarts: on each map, in practice mode and challenge mode, the level is restarted
# once to keep its start and then -Restarts times from it, in a game started with instant
# savestates and with W held from the second one on. Checks in console.log that every restart
# - is instant, and lands the chosen seconds before the player can go (arrival elevators),
# - tells its events in a real restart's order, each one once: one attempt, one demo,
# - has W pressed within the first ticks,
# and prints the time from the key to playing beside a real restart's. Exit code 0 on PASS.
# With -NoMemory no savestate can be made: one notice, and every restart loads the level.
#
#   pwsh tests/game/instant_restart.ps1
#   pwsh tests/game/instant_restart.ps1 -Maps sp_a1_intro3 -Restarts 3 -NoMemory
param(
    # one with an arrival elevator, one without.
    [string[]]$Maps = @('sp_a1_intro3', 'sp_a2_bts2'),
    [int]$Restarts = 20,
    [switch]$NoMemory,
    [string]$Build = '',
    [string]$Game = '',
    [switch]$KeepData
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)

# the default of "Time before the start", and how far a landing may be off: two frames.
$lead = 3.0
$tolerance = 0.07

# long enough to hear an elevator's door, 3 s after the landing.
$play = 'p2sr_wait_seconds 4'

$lines = @('p2sr_wait 30', 'p2sr_mode practice', 'p2sr_setting_toggle console_details', 'bind w')
if ($NoMemory) { $lines += 'p2sr_test_no_memory' }

foreach ($map in $Maps) {
    $lines += 'p2sr_debug_events 0', "p2sr_practice_start $map cm", 'p2sr_wait_event level_start 180'

    # the first attempt shows when the player can go: they walk off, or a door opens for them.
    $lines += 'p2sr_debug_events 1', 'p2sr_wait 60', 'p2sr_test_key w down', 'p2sr_wait_seconds 5', 'p2sr_test_key w up'

    # the one that keeps the start, and a real restart after it: to compare with, and the start stays kept.
    $lines += "echo MAKING $map", 'p2sr_restart', 'p2sr_wait_event level_start 180', $play
    $lines += "echo REAL $map", 'p2sr_restart full', 'p2sr_wait_event level_start 180', $play

    for ($restart = 1; $restart -le $Restarts; ++$restart) {
        if ($restart -eq 2) { $lines += 'p2sr_test_key w down', 'p2sr_wait 5' }
        $lines += "echo RESTART $map $restart", 'p2sr_debug_events 2', 'p2sr_restart'
        $lines += 'p2sr_wait_event level_start 180', 'p2sr_wait 20', 'p2sr_debug_events 1', $play
    }
    $lines += 'p2sr_test_key w up', 'echo DONE'
}
$lines += 'p2sr_status', 'p2sr_pass'

$name = 'p2sr-instant-restart-' + [guid]::NewGuid().ToString('N')
$script = Join-Path ([IO.Path]::GetTempPath()) "$name.cfg"
$data = Join-Path ([IO.Path]::GetTempPath()) $name
Set-Content -LiteralPath $script -Value ($lines -join "`n") -Encoding ASCII
New-Item -ItemType Directory -Force -Path $data | Out-Null

$failed = $false
function Test-Check([string]$name, [bool]$ok, [string]$detail) {
    if ($ok) { Write-Host "ok: $name" } else { Write-Host "FAIL: $name ($detail)"; $script:failed = $true }
}

# the log's lines from a marker the script echoed up to the next one.
function Get-Attempt([string[]]$log, [string]$marker) {
    $inside = $false
    foreach ($line in $log) {
        if ($line -match '^(REAL|MAKING|RESTART|DONE)\b') { $inside = $line.Trim() -eq $marker }
        elseif ($inside) { $line }
    }
}

# the names of the events that make up a restart, in the order they came.
function Get-Order([string[]]$attempt) {
    $told = 'cm_timer_stop|demo_stop|level_end|map_loaded|restart|level_start|player_spawn|cm_timer_start|demo_start'
    $names = $attempt | Where-Object { $_ -match "\[p2sr\] event ($told) " } | ForEach-Object {
        [regex]::Match($_, 'event (\w+)').Groups[1].Value
    }

    return $names -join ' '
}

# the value of a "name=value" on the first line that matches, as a number.
function Get-Number([string[]]$attempt, [string]$pattern) {
    $line = $attempt | Where-Object { $_ -match $pattern } | Select-Object -First 1
    if ($line) { return [int][regex]::Match($line, $pattern).Groups[1].Value }
    return $null
}

# the milliseconds between a marker and the level_start the script saw after it (p2sr.log has the times).
function Get-RealTime([string[]]$log, [string]$marker) {
    $from = $null
    foreach ($line in $log) {
        if ($line -match "^(\S+) .*test: echo $marker\s*$") { $from = [TimeSpan]$Matches[1] }
        elseif ($null -ne $from -and $line -match '^(\S+) .*test: saw level_start') {
            return [int]([TimeSpan]$Matches[1] - $from).TotalMilliseconds
        }
    }
}

function Test-Map([string]$map, [string[]]$log, [string[]]$times) {
    # map_loaded is the one event an instant restart doesn't have.
    $real = Get-Order (Get-Attempt $log "REAL $map")
    $instant = $real -replace 'map_loaded ', ''
    $making = Get-Order (Get-Attempt $log "MAKING $map")
    Test-Check "$map`: keeping the start tells a real restart's events" ($making -eq $real) "$making, not $real"

    $wrong = @(); $milliseconds = @(); $leads = @(); $keys = @()
    for ($restart = 1; $restart -le $Restarts; ++$restart) {
        $attempt = @(Get-Attempt $log "RESTART $map $restart")
        $order = Get-Order $attempt
        $expected = if ($NoMemory) { $real } else { $instant }
        if ($order -ne $expected) { $wrong += "$restart`: $order" }

        $line = $attempt | Where-Object { $_ -match 'instant restart: at the start after (\d+) ms' }
        if ($line) { $milliseconds += [int][regex]::Match($line, 'after (\d+) ms').Groups[1].Value }

        $start = Get-Number $attempt 'event level_start .*tick=(\d+)'
        $door = Get-Number $attempt 'arrival_elevator-open .*input=Trigger .*tick=(\d+)'
        if ($null -ne $door) { $leads += ($door - $start) / 60.0 }

        # the held W, in ticks after the landing.
        $pressed = Get-Number ($attempt | Select-Object -Skip ([array]::FindIndex(
                    [string[]]$attempt, [Predicate[string]] { $args[0] -match 'event level_start' }))
        ) "event frame .*map=$map tick=(\d+) .*buttons=0x[0-9a-f]*[89a-f] "
        if ($restart -ge 2 -and $null -ne $pressed) { $keys += $pressed - $start }
    }

    Test-Check "$map`: $Restarts restarts in a real one's order, one attempt and one demo each" (
        $wrong.Count -eq 0
    ) "expected $expected; $($wrong | Select-Object -First 2)"
    if ($NoMemory) {
        Test-Check "$map`: no restart was instant" ($milliseconds.Count -eq 0) "$($milliseconds.Count) were"
        return
    }

    Test-Check "$map`: every restart was instant" ($milliseconds.Count -eq $Restarts) "$($milliseconds.Count) were"
    $range = $milliseconds | Measure-Object -Minimum -Maximum -Average
    $before = Get-RealTime $times "REAL $map"
    Write-Host ("  from the key to playing: {0} to {1} ms, {2:0} on average; a real restart {3} ms" -f
        $range.Minimum, $range.Maximum, $range.Average, $before)

    $slow = @($keys | Where-Object { $_ -gt 4 })
    Test-Check "$map`: the held W counts within 4 ticks" (
        $keys.Count -eq $Restarts - 1 -and $slow.Count -eq 0
    ) "seen $($keys.Count) times, after $($keys -join ' ') ticks"

    if ($leads.Count -eq 0) { Write-Host "  $map has no arrival elevator"; return }
    $off = @($leads | Where-Object { [math]::Abs($_ - $lead) -gt $tolerance })
    Test-Check "$map`: the door opens $lead s after the landing" (
        $leads.Count -eq $Restarts -and $off.Count -eq 0
    ) ($leads -join ' ')
    $range = $leads | Measure-Object -Minimum -Maximum
    Write-Host ("  the door opened {0:0.00} to {1:0.00} s after the landing" -f $range.Minimum, $range.Maximum)
}

try {
    $arguments = @{ Script = $script; DataFolder = $data; TimeoutSeconds = 600; InstantSavestates = $true }
    if ($Build) { $arguments.Build = $Build }
    if ($Game) { $arguments.Game = $Game }
    & (Join-Path $repo 'scripts/game_test.ps1') @arguments 6>&1 | Select-Object -Last 3 | ForEach-Object { Write-Host "$_" }
    Test-Check 'the game run' ($LASTEXITCODE -eq 0) "exit code $LASTEXITCODE"

    $log = @(Get-Content -LiteralPath (Join-Path $data 'logs/console.log') -Encoding UTF8)
    $times = @(Get-Content -LiteralPath (Join-Path $data 'logs/p2sr.log') -Encoding UTF8)
    foreach ($map in $Maps) { Test-Map $map $log $times }

    if ($NoMemory) {
        $notices = @($log | Where-Object { $_ -match 'Restarts load the level here' })
        Test-Check 'one notice for each map' ($notices.Count -eq $Maps.Count) "$($notices.Count) notices"
    }

    $demos = @(Get-ChildItem -LiteralPath (Join-Path $data 'demos') -Filter '*.dem' -Recurse)
    $attempts = @($log | Where-Object { $_ -match 'event cm_timer_start ' }).Count
    Write-Host "attempts: $attempts, demos: $($demos.Count)"
} finally {
    Remove-Item -LiteralPath $script -Force -ErrorAction SilentlyContinue
    if ($KeepData) {
        Write-Host "user data kept in $data"
    } else {
        Remove-Item -LiteralPath $data -Recurse -Force -ErrorAction Continue
    }
}

if ($failed) { Write-Host 'FAIL'; exit 1 }
Write-Host 'PASS'

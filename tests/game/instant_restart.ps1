#!/usr/bin/env pwsh
# Instant restarts: on each map, in practice mode and challenge mode, the level is restarted as
# soon as it shows, and once the player could go -Restarts times, in a game started with instant
# savestates and with W held from the second one on. Checks in console.log that every restart
# - is instant, and lands the chosen seconds before the player can go (arrival elevators),
# - tells its events in a real restart's order, each one once: one attempt, one demo,
# - has W pressed within the first ticks,
# and prints the time from the key to playing beside a real restart's. Exit code 0 on PASS.
# With -NoMemory no savestate can be made: one notice, and every restart loads the level.
# With -FrameSleep every frame takes that many milliseconds longer, as on a busy PC.
# A coop map is played in Solo Co-op, from the run's start. With -Partner a recorded partner plays that
# robot: it is on its run from the timer's start, and places its portals when it does after a real
# restart.
#
#   pwsh tests/game/instant_restart.ps1
#   pwsh tests/game/instant_restart.ps1 -Maps mp_coop_doors -Restarts 3
#   pwsh tests/game/instant_restart.ps1 -Maps mp_coop_catapult_catch -Partner orange
#   pwsh tests/game/instant_restart.ps1 -Maps sp_a1_intro3 -Restarts 3 -NoMemory
param(
    # one with an arrival elevator, one without.
    [string[]]$Maps = @('sp_a1_intro3', 'sp_a2_bts2'),
    [int]$Restarts = 20,

    # "Wait after a restart", in seconds.
    [double]$Lead = 3.0,
    [switch]$NoMemory,
    [int]$FrameSleep = 0,
    [ValidateSet('', 'blue', 'orange')][string]$Partner = '',
    [string]$Build = '',
    [string]$Game = '',
    [switch]$KeepData
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)

. (Join-Path $repo 'scripts/lib/test_settings.ps1')
. (Join-Path $repo 'scripts/lib/frame_ticks.ps1')

# long enough to hear an elevator's door, 3 s after the landing, or up to a partner's first portal.
$play = if ($Partner) { 'p2sr_wait_event portal_placed 30' } else { 'p2sr_wait_seconds 4' }

$lines = @('p2sr_wait 30', 'p2sr_mode practice', 'p2sr_compare wr', 'p2sr_toggle console_details', 'bind w')
if ($NoMemory) { $lines += 'p2sr_test_no_memory' }

foreach ($map in $Maps) {
    $start = if ($Partner) { "p2sr_practice_partner $map" } else { "p2sr_practice_start $map cm" }
    $lines += 'p2sr_debug_events 1', $start, 'p2sr_wait_event level_start 180'

    # at once, before anybody knows when the player can go.
    $lines += "echo FIRST $map", 'p2sr_restart', 'p2sr_wait_event level_start 180'

    # that attempt shows it: they walk off, a door opens for them, or they drop.
    $lines += 'p2sr_wait 60', 'p2sr_test_key w down', 'p2sr_wait_seconds 5', 'p2sr_test_key w up'

    # an instant restart would take it back, so it comes before the load that keeps the start.
    if ($FrameSleep) { $lines += 'sv_cheats 1', "host_sleep $FrameSleep" }

    # a real restart to compare with, from which the first one below makes its landing.
    $lines += "echo REAL $map", 'p2sr_restart full', 'p2sr_wait_event level_start 180', $play

    for ($restart = 1; $restart -le $Restarts; ++$restart) {
        if ($restart -eq 2) { $lines += 'p2sr_test_key w down', 'p2sr_wait 5' }
        $lines += "echo RESTART $map $restart", 'p2sr_debug_events 2', 'p2sr_restart'
        $lines += 'p2sr_wait_event level_start 180', 'p2sr_wait 20', 'p2sr_debug_events 1', $play
    }
    $lines += 'p2sr_test_key w up', 'echo DONE', 'host_sleep 0'
}
$lines += 'p2sr_status', 'p2sr_pass'

$name = 'p2sr-instant-restart-' + [guid]::NewGuid().ToString('N')
$script = Join-Path ([IO.Path]::GetTempPath()) "$name.cfg"
$data = Join-Path ([IO.Path]::GetTempPath()) $name
Set-Content -LiteralPath $script -Value ($lines -join "`n") -Encoding ASCII
$settings = @("instant_restart_lead = $Lead")
if ($Partner) { $settings += "recorded_partner_robot = `"$Partner`"" }
Write-TestSettings $data $settings

$failed = $false
function Test-Check([string]$name, [bool]$ok, [string]$detail) {
    if ($ok) { Write-Host "ok: $name" } else { Write-Host "FAIL: $name ($detail)"; $script:failed = $true }
}

# the log's lines from a marker the script echoed up to the next one.
function Get-Attempt([string[]]$log, [string]$marker) {
    $inside = $false
    foreach ($line in $log) {
        if ($line -match '^(FIRST|REAL|RESTART|DONE)\b') { $inside = $line.Trim() -eq $marker }
        elseif ($inside) { $line }
    }
}

# the names of the events that make up a restart, in the order they came, and the demos started: a recording
# starts some frames into the level, before or after the timer.
function Get-Order([string[]]$attempt) {
    $told = 'cm_timer_stop|demo_stop|level_end|map_loaded|restart|level_start|player_spawn|cm_timer_start'
    $names = $attempt | Where-Object { $_ -match "\[p2sr\] event ($told) " } | ForEach-Object {
        [regex]::Match($_, 'event (\w+)').Groups[1].Value
    }

    $demos = @($attempt | Where-Object { $_ -match 'event demo_start ' }).Count
    return "$($names -join ' '), $demos demo(s)"
}

# the value of a "name=value" on the first line that matches, as a number.
function Get-Number([string[]]$attempt, [string]$pattern) {
    $line = $attempt | Where-Object { $_ -match $pattern } | Select-Object -First 1
    if ($line) { return [int][regex]::Match($line, $pattern).Groups[1].Value }
    return $null
}

# the seconds from the level's start until the player can go: null without an elevator or a drop.
function Get-Lead([string[]]$attempt) {
    $start = Get-Number $attempt 'event level_start .*tick=(\d+)'
    $go = Get-Number $attempt 'arrival_elevator-open .*input=Trigger .*tick=(\d+)'
    if ($null -eq $go) { $go = Get-Number $attempt 'event player_spawn player=0 tick=(\d+)' }
    if ($null -ne $go) { return ($go - $start) / 60.0 }
}

# the portals of the partner's run that came in our game too, with when.
function Get-Portals([string[]]$attempt) {
    return @($attempt | Where-Object { $_ -match 'its portal of .* happened in our game at run tick' }) -join "`n"
}

# the partner's run starts with our timer, and its portals come when they do after a real restart.
function Test-Partner([string]$map, [string[]]$log) {
    $portals = Get-Portals (Get-Attempt $log "REAL $map")
    $late = @(); $elsewhere = @()
    for ($restart = 1; $restart -le $Restarts; ++$restart) {
        $attempt = @(Get-Attempt $log "RESTART $map $restart")
        $ours = Get-Number $attempt 'our timer started at server tick (\d+)'
        $theirs = Get-Number $attempt "our timer started at .*the run's at (\d+)"
        if ($null -eq $ours -or $ours -ne $theirs) { $late += "$restart`: $ours, not $theirs" }

        # one of the two may have ended before the other's last portal.
        $placed = Get-Portals $attempt
        $same = $portals.StartsWith($placed) -or $placed.StartsWith($portals)
        if (-not $placed -or -not $portals -or -not $same) { $elsewhere += "$restart`: $placed" }
    }

    Test-Check "$map`: the partner's run started with our timer each time" ($late.Count -eq 0) "$late"
    Test-Check "$map`: its portals came as after a real restart" (
        $elsewhere.Count -eq 0
    ) "expected $portals; $($elsewhere | Select-Object -First 2)"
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

    # from the level's end on: the loaded attempt's demo and timer may only start after the marker, or not at all.
    $first = (Get-Order (Get-Attempt $log "FIRST $map")) -replace '^.*(level_end.*),.*', '$1'
    $expected = $real -replace '^.*(level_end.*),.*', '$1'
    if (-not $NoMemory) { $expected = $expected -replace 'map_loaded ', '' }
    Test-Check "$map`: the restart right after the load is like a real one" (
        $first -eq $expected
    ) "$first, not $expected"

    # a coop run's timer counts, then starts again from zero as the run begins: a landing has only that one.
    $real = $real -replace 'cm_timer_start cm_timer_start', 'cm_timer_start'
    $instant = $real -replace 'map_loaded ', ''

    $wrong = @(); $milliseconds = @(); $leads = @(); $keys = @()
    for ($restart = 1; $restart -le $Restarts; ++$restart) {
        $attempt = @(Get-Attempt $log "RESTART $map $restart")
        $order = Get-Order $attempt
        $expected = if ($NoMemory) { $real } else { $instant }
        if ($order -ne $expected) { $wrong += "$restart`: $order" }

        $line = $attempt | Where-Object { $_ -match 'instant restart: at the start after (\d+) ms' }
        if ($line) { $milliseconds += [int][regex]::Match($line, 'after (\d+) ms').Groups[1].Value }

        $attemptLead = Get-Lead $attempt
        if ($null -ne $attemptLead) { $leads += $attemptLead }

        # the held W, in ticks after the landing.
        $start = Get-Number $attempt 'event level_start .*tick=(\d+)'
        $pressed = Get-Number ($attempt | Select-Object -Skip ([array]::FindIndex(
                    [string[]]$attempt, [Predicate[string]] { $args[0] -match 'event level_start' }))
        ) "event frame .*map=$map tick=(\d+) .*buttons=0x[0-9a-f]*[89a-f] "
        if ($restart -ge 2 -and $null -ne $pressed) { $keys += $pressed - $start }
    }

    Test-Check "$map`: $Restarts restarts in a real one's order, one attempt and one demo each" (
        $wrong.Count -eq 0
    ) "expected $expected; $($wrong | Select-Object -First 2)"
    if ($Partner) { Test-Partner $map $log }
    if ($NoMemory) {
        Test-Check "$map`: no restart was instant" ($milliseconds.Count -eq 0) "$($milliseconds.Count) were"
        return
    }

    Test-Check "$map`: every restart was instant" ($milliseconds.Count -eq $Restarts) "$($milliseconds.Count) were"
    $range = $milliseconds | Measure-Object -Minimum -Maximum -Average
    $before = Get-RealTime $times "REAL $map"
    Write-Host ("  from the key to playing: {0} to {1} ms, {2:0} on average; a real restart {3} ms" -f
        $range.Minimum, $range.Maximum, $range.Average, $before)

    # two frames of this machine, and four ticks at least.
    $frame = Get-FrameTicks $log
    $late = [math]::Max(4, 2 * $frame)
    Write-Host "  a frame here runs up to $frame ticks"

    $slow = @($keys | Where-Object { $_ -gt $late })
    Test-Check "$map`: the held W counts within $late ticks" (
        $keys.Count -eq $Restarts - 1 -and $slow.Count -eq 0
    ) "seen $($keys.Count) times, after $($keys -join ' ') ticks"

    if ($leads.Count -eq 0) { Write-Host "  $map has no arrival elevator"; return }

    # a level that takes less than that gives its whole start. a coop run starts 72 ticks before the drop.
    $wanted = [math]::Min($Lead, (Get-Lead (Get-Attempt $log "REAL $map")))
    if ($map -like 'mp_coop_*') { $wanted = 1.2 }
    $off = @($leads | Where-Object { [math]::Abs($_ - $wanted) * 60 -gt $late })
    Test-Check ("$map`: the player can go {0:0.00} s after the landing" -f $wanted) (
        $leads.Count -eq $Restarts -and $off.Count -eq 0
    ) ($leads -join ' ')
    $range = $leads | Measure-Object -Minimum -Maximum
    Write-Host ("  the player could go {0:0.00} to {1:0.00} s after the landing" -f $range.Minimum, $range.Maximum)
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

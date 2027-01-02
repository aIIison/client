#!/usr/bin/env pwsh
# How an online full game run starts, between two hidden copies of the game (docs/testing-coop.md): the coop lobby, the
# progress reset for both players, and Restart from either one. The lobby's session and both players' finished levels are
# pretended (src/features/coop/test_session.h). The resets are the game's own and would clear what the Steam account has
# saved, so the test stops at once on an account with a finished coop level. Exits 1 when a step went wrong.
#
#   pwsh tests/game/coop_run_start.ps1
#   pwsh tests/game/coop_run_start.ps1 -Lag 150 -Loss 3      the same over a bad connection
param(
    # a bad connection: how many milliseconds later a packet comes, each way, and how many percent never do.
    [int]$Lag = 0,
    [double]$Loss = 0,
    [int]$Port = 27215,
    [string]$Build = '',
    [string]$Game = '',
    [switch]$KeepData
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
. (Join-Path $repo 'scripts/lib/build_folder.ps1')
. (Join-Path $repo 'scripts/lib/test_checks.ps1')

$firstMap = 'mp_coop_start'
$thirdMap = 'mp_coop_race_2'
$limit = 600

# how long a reset may take until both players' is known, and how long a player waits in the third level before Restart.
$resetSeconds = 3
$waitSeconds = 3
$ticksPerSecond = 60

$folder = Join-Path ([IO.Path]::GetTempPath()) ('p2sr-coop-run-start-' + [guid]::NewGuid().ToString('N'))
$session = Join-Path $folder 'session'
New-Item -ItemType Directory -Force -Path $session | Out-Null

# -- the two scripts --

# both wait for the run's first level to run for both players.
$startSteps = @('p2sr_wait_event coop_level_resume 120', 'p2sr_wait_seconds 6', "p2sr_expect_state map $firstMap", 'p2sr_expect_state partner 1')

# the run goes on to its third level, whose players have finished maps again.
function Get-WaySteps([bool]$IsHost) {
    if ($IsHost) { 'p2sr_wait_seconds 3'; "changelevel $thirdMap" }
    'p2sr_wait_event coop_level_resume 120'
    "p2sr_expect_state map $thirdMap"
    'p2sr_test_lobby finish'
    "p2sr_wait_seconds $waitSeconds"
}

# the host, the guest or both restart the run. the one who doesn't has looked by then. of both the guest presses later: the
# host is loading the run's first level by then, and the guest doesn't know it yet.
function Get-RestartSteps([string]$Who, [bool]$IsHost) {
    Get-WaySteps $IsHost
    'p2sr_expect_state match_session 0'
    "echo [start] restart by $Who"
    if ($Who -eq 'both' -and -not $IsHost) { 'p2sr_wait_seconds 2' }
    if ($Who -in 'both', $(if ($IsHost) { 'host' } else { 'guest' })) { 'p2sr_restart' }
    $startSteps
    'p2sr_status'
}

# the host restarts the run as soon as its own game has loaded the third level, with the guest still on its way there.
function Get-EarlyRestartSteps([bool]$IsHost) {
    'p2sr_test_lobby finish'
    if ($IsHost) { 'p2sr_wait_seconds 3'; "changelevel $thirdMap" }
    'p2sr_wait_event map_loaded 120'
    "p2sr_expect_state map $thirdMap"
    'echo [start] restart while the guest loads'
    if ($IsHost) { 'p2sr_restart' }
    'p2sr_wait_event map_loaded 120'
    $startSteps
    'p2sr_status'
}

function Get-Script([bool]$IsHost) {
    "p2sr_time_limit $limit"
    'p2sr_wait_seconds 3'
    'p2sr_debug_events 1'
    # the game says then what it stores of a player's progress.
    'developer 1'
    'p2sr_expect_state match_session 0'
    'p2sr_expect_state saved_maps 0'
    'echo [start] saved before'
    'p2sr_coop_lobby saved'
    "p2sr_test_lobby pair `"$($session.Replace('\', '/'))`" $Port"

    if ($IsHost) {
        # from its first server on: the game crashes when the next one runs in another network mode.
        'sv_allow_lobby_connect_only 0'
        'sv_lan 1'

        # alone first. it comes back to a lobby of its own.
        'p2sr_fullgame_new'
        'p2sr_wait_seconds 2'
        'echo [start] alone'
        'p2sr_coop_lobby reset'
        'p2sr_coop_lobby reset'
        'p2sr_wait_event map_loaded 120'
        'p2sr_wait_seconds 20'
        'p2sr_expect_state map'
        'p2sr_coop_lobby'

        # its own splitscreen game never gets going with this on.
        'net_usesocketsforloopback 1'
        'echo p2sr_coop_host_ready'
        'p2sr_wait_seconds 45'

        # the partner has progress of their own: it is asked for again.
        'p2sr_expect_state match_session 0'
        'echo [start] together'
        'p2sr_coop_lobby start'
        'p2sr_wait_seconds 1'
        'p2sr_expect_state map'
        'p2sr_coop_lobby reset'
    } else {
        'net_usesocketsforloopback 1'
        'p2sr_test_lobby join'
        'echo [start] together'
    }

    # once where the two meet, and again after the reset.
    'p2sr_wait_event coop_level_resume 120'
    $startSteps
    'p2sr_status'
    Get-RestartSteps 'host' $IsHost
    Get-RestartSteps 'guest' $IsHost
    Get-RestartSteps 'both' $IsHost
    Get-EarlyRestartSteps $IsHost

    'p2sr_expect_state match_session 0'
    'echo [start] saved after'
    'p2sr_coop_lobby saved'
    'echo [start] end'
    if ($IsHost) { 'p2sr_wait_seconds 3' }
    'p2sr_pass'
}

# -- the run --

$hostScript = Join-Path $folder 'host.cfg'
$guestScript = Join-Path $folder 'guest.cfg'
[IO.File]::WriteAllLines($hostScript, [string[]]@(Get-Script $true))
[IO.File]::WriteAllLines($guestScript, [string[]]@(Get-Script $false))

$arguments = @{
    HostScript     = $hostScript
    GuestScript    = $guestScript
    # the filter would hide what the game says it saves.
    HostSettings   = @('fullgame_category = coop_amc', 'console_hide_known = 0')
    GuestSettings  = @('console_hide_known = 0')
    TimeoutSeconds = $limit
    KeepData       = $true
    Lag            = $Lag
    Loss           = $Loss
    Port           = $Port
}
if ($Build) { $arguments.Build = $Build }
if ($Game) { $arguments.Game = $Game }
$output = @(& (Join-Path $repo 'scripts/coop_test.ps1') @arguments 6>&1 | ForEach-Object { "$_" })
$passed = $LASTEXITCODE -eq 0
$data = @{}
foreach ($line in $output) {
    if ($line -match '^(PASS|FAIL|a game crashed)') { Write-Host $line }
    if ($line -match '^(host|guest) user data kept in (.+)$') { $data[$Matches[1]] = $Matches[2].Trim() }
}

# -- what both saw --

$failed = $false
Test-Check 'both scripts ran to their end' $passed 'the line above says where'

# the console ends a mark with a space.
$logs = @{}
foreach ($side in 'host', 'guest') {
    $logs[$side] = @([IO.File]::ReadAllLines((Join-Path $data[$side] 'logs/console.log')) | ForEach-Object { $_.TrimEnd() })
}

# the part of a side's log behind a mark, up to the next one.
function Get-Part([string]$Side, [string]$Mark) {
    $at = [array]::IndexOf($logs[$Side], "[start] $Mark")
    if ($at -lt 0) { return '' }

    $part = New-Object Collections.Generic.List[string]
    foreach ($line in ($logs[$Side] | Select-Object -Skip ($at + 1))) {
        if ($line -like '`[start`] *') { break }
        $part.Add($line)
    }

    return $part -join "`n"
}

# the seconds a reset took on the host's server: from both players being in the level to the level's end, without what the
# script waited in between. -1 when the log doesn't say.
function Get-ResetSeconds([string]$Mark, [int]$Waited) {
    $log = $logs['host'] -join "`n"
    $from = $log.IndexOf("[start] $Mark")
    if ($from -lt 0) { return -1 }

    $end = [regex]::Match($log.Substring($from), 'event level_end map=\S+ tick=(\d+)')
    if (-not $end.Success) { return -1 }

    $resumes = [regex]::Matches($log.Substring(0, $from + $end.Index), 'event coop_level_resume map=\S+ tick=(\d+)')
    if ($resumes.Count -eq 0) { return -1 }

    $ticks = [int]$end.Groups[1].Value - [int]$resumes[$resumes.Count - 1].Groups[1].Value
    return [math]::Round($ticks / $ticksPerSecond - $Waited, 1)
}

# how often the run's first level starts behind the mark. -1 waited: the reset waits for the guest's load too, which takes
# as long as it takes.
function Test-Start([string]$Mark, [int]$Waited, [int]$Loads = 1) {
    if ($Waited -ge 0) {
        $seconds = Get-ResetSeconds $Mark $Waited
        Test-Reading "$Mark`: the reset takes at most $resetSeconds seconds" ($seconds -ge 0 -and $seconds -le $resetSeconds) "$seconds seconds"
    }

    Test-Check "$Mark`: the guest is told" ((Get-Part 'guest' $Mark) -match '\[p2sr\] message: Coop progress reset for both of you') 'no message'

    foreach ($side in 'host', 'guest') {
        $part = Get-Part $side $Mark

        # every one of these restarts works, so nobody is told otherwise.
        $wrong = @([regex]::Matches($part, "message: (.*(didn't|Couldn't).*)") | ForEach-Object { $_.Groups[1].Value.Trim() })
        Test-Check "$Mark`: the $side isn't told that it failed" (-not $wrong.Count) ($wrong -join '; ')

        $starts = [regex]::Matches($part, "event level_start map=$firstMap").Count
        Test-Check "$Mark`: the $side stays in the session" ($starts -eq $Loads -and $part -notmatch $leftServer) "$starts starts, or it left the server"
    }
}

# the server says so when it or a player leaves, as it does after the host's reset alone.
$leftServer = '(?m)^Dropped .+ from server'

$alone = Get-Part 'host' 'alone'
Test-Check 'alone: the host''s own progress is reset' ($alone -match 'message: Your coop progress is reset') 'no message'
Test-Check 'alone: the host is at the menu again' ($alone -match $leftServer) 'the server still ran'
Test-Check 'together: the reset is asked for again' ((Get-Part 'host' 'together') -match "message: Not everyone's progress is reset yet") 'no question'

# the players meet in the run's first level, which is where the reset runs.
Test-Start 'together' 0 2
Test-Start 'restart by host' $waitSeconds
Test-Start 'restart by guest' $waitSeconds
Test-Start 'restart by both' $waitSeconds
Test-Start 'restart while the guest loads' -1

# what each start's demo says of the reset before it. over a bad connection a reset takes long enough for a demo of its own.
$validator = Join-Path $(if ($Build) { $Build } else { Get-BuildFolder }) "demo_validator$(if ($env:OS -eq 'Windows_NT') { '.exe' })"
$resets = @(
    Get-ChildItem -Path (Join-Path $data['host'] 'demos') -Recurse -Filter "*$firstMap*.dem" |
        ForEach-Object { (Get-DemoReport $validator $_.FullName) -match 'state coop_run_reset = off own=reset' }
)
$unanswered = @($resets -notmatch 'partner=answered')
Test-Check 'the demo of each of the five starts says that both players'' progress was reset' ($resets.Count -ge 5 -and -not $unanswered) "$($unanswered.Count) of $($resets.Count) without the partner's"

# the account's own.
foreach ($side in 'host', 'guest') {
    $before, $after = 'saved before', 'saved after' | ForEach-Object { , (Get-Matches ((Get-Part $side $_) -split "`n") '^\[p2sr\] saved (MP\..+)$') }
    Test-Check "the $side's saved progress is as before" ($before.Count -gt 0 -and ($before -join ' ') -eq ($after -join ' ')) "$($before.Count) and $($after.Count) values"
}

if ($KeepData) { foreach ($side in $data.Keys) { Write-Host "$side data: $($data[$side])" } }
else { foreach ($side in $data.Keys) { Remove-Item -LiteralPath $data[$side] -Recurse -Force } }
Remove-Item -LiteralPath $folder -Recurse -Force
exit [int]$failed

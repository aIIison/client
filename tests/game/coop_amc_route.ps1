#!/usr/bin/env pwsh
# An online All Main Courses run between two hidden copies of the game (docs/testing-coop.md), from mp_coop_start to the
# end of the last level. Each level ends the way the game ends it, a few seconds after it started. After every level the
# host's and the guest's run have to be the same. Exits 1 when they aren't, or when a player lost the other.
#
#   pwsh tests/game/coop_amc_route.ps1                                      the whole run
#   pwsh tests/game/coop_amc_route.ps1 -Part c1                             one course, in its own category
#   pwsh tests/game/coop_amc_route.ps1 -From mp_coop_laser_2 -To mp_coop_laser_crusher
#   pwsh tests/game/coop_amc_route.ps1 -From mp_coop_rat_maze -To mp_coop_rat_maze -Lag 50 -Settings 'game_options.fps_max = 1000'
#
# -From and -To play a part of the whole run: it starts in mp_coop_start, and the host goes on to -From from there.
# ent_fire needs sv_cheats, so the run never counts. Nothing is saved for the account: without a match session the game
# refuses it, and the test ends before a level's end when there is one.
param(
    [ValidateSet('', 'c1', 'c2', 'c3', 'c4', 'c5')][string]$Part = '',
    [string]$From = '',
    [string]$To = '',
    # a bad connection: how many milliseconds later a packet comes, each way, and how many percent never do.
    [int]$Lag = 0,
    [double]$Loss = 0,
    # trouble in every level but the run's first, in seconds: the line between the two is dead, the host's game stands
    # still, or the guest's stands still while it loads the next level.
    [double]$Cut = 0,
    [double]$HostHitch = 0,
    [double]$SlowLoad = 0,
    # the host leaves that long after the run's finish, and nobody asks for a new run.
    [double]$HostLeaves = -1,
    # more lines of settings.ini for both sides.
    [string[]]$Settings = @(),
    [int]$Port = 27215,
    [string]$Build = '',
    [string]$Game = '',
    [switch]$KeepData
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
. (Join-Path $repo 'scripts/lib/build_folder.ps1')
. (Join-Path $repo 'scripts/lib/test_checks.ps1')

# -- the route --

$hub = 'mp_coop_lobby_3'
$lastLevel = 'mp_coop_paint_longjump_intro'
$courses = @(
    @('mp_coop_doors', 'mp_coop_race_2', 'mp_coop_laser_2', 'mp_coop_rat_maze', 'mp_coop_laser_crusher', 'mp_coop_teambts'),
    @('mp_coop_fling_3', 'mp_coop_infinifling_train', 'mp_coop_come_along', 'mp_coop_fling_1', 'mp_coop_catapult_1',
        'mp_coop_multifling_1', 'mp_coop_fling_crushers', 'mp_coop_fan'),
    @('mp_coop_wall_intro', 'mp_coop_wall_2', 'mp_coop_catapult_wall_intro', 'mp_coop_wall_block', 'mp_coop_catapult_2',
        'mp_coop_turret_walls', 'mp_coop_turret_ball', 'mp_coop_wall_5'),
    @('mp_coop_tbeam_redirect', 'mp_coop_tbeam_drill', 'mp_coop_tbeam_catch_grind_1', 'mp_coop_tbeam_laser_1',
        'mp_coop_tbeam_polarity', 'mp_coop_tbeam_polarity2', 'mp_coop_tbeam_polarity3', 'mp_coop_tbeam_maze',
        'mp_coop_tbeam_end'),
    @('mp_coop_paint_come_along', 'mp_coop_paint_redirect', 'mp_coop_paint_bridge', 'mp_coop_paint_walljumps',
        'mp_coop_paint_speed_fling', 'mp_coop_paint_red_racer', 'mp_coop_paint_speed_catch', $lastLevel)
)

# what ends a level, where it isn't the relay most of them have.
$explode = 'ent_fire @relay_explode_bots_transition Trigger'
$endings = @{
    mp_coop_laser_crusher = @('ent_fire InstanceAuto8-debug_change_to_next_map Trigger')
    mp_coop_teambts       = @($explode)
    mp_coop_fan           = @($explode)
    mp_coop_wall_5        = @($explode)
    mp_coop_tbeam_end     = @($explode)
    $lastLevel            = @('ent_fire vault-coopman_taunt SetStateATrue', 'ent_fire vault-coopman_taunt SetStateBTrue')
}

# levels that a player starts again with Reload level before they are played to their end.
$reloads = @{ mp_coop_race_2 = 'guest'; mp_coop_laser_2 = 'host' }

# a level of the route: the commands that end it and whose they are, how long it is played before, and what both see of
# its end.
function New-Level([string]$Map, [string[]]$Ending, [string]$EndedBy = 'host') {
    if (-not $Ending) { $Ending = $endings[$Map] }
    if (-not $Ending) { $Ending = @('ent_fire debug_change_to_next_map Trigger') }

    # Rat Maze makes both robots taunt together, which has ended games (#2413).
    $seconds = if ($Map -eq 'mp_coop_rat_maze') { 12 } else { 2 }

    # only the game's own way out of a level plays the movie.
    $seen = if ($Ending[0] -like 'ent_fire *') { 'coop_level_transition' } else { 'level_end' }
    return @{ Map = $Map; Ending = $Ending; EndedBy = $EndedBy; Seconds = $seconds; Seen = $seen }
}

function Get-Course([int]$Number) {
    foreach ($map in $courses[$Number - 1]) {
        if ($reloads[$map]) { New-Level $map @('p2sr_restart full') $reloads[$map] }
        New-Level $map
    }
}

# the way into a course, from the hub.
function Get-HubVisit([int]$Number) {
    $relay = if ($Number -eq 5) { 'track5-rl_start_exit_finished' } else { "track$Number-rl_start_exit" }
    return New-Level $hub @("ent_fire $relay Trigger")
}

function Get-WholeRun {
    New-Level 'mp_coop_start'

    foreach ($number in 1..5) {
        # runners restart the last hub, which skips what GLaDOS says there.
        if ($number -eq 5) { New-Level $hub @('restart_level') }

        Get-HubVisit $number
        Get-Course $number
    }
}

# the chosen part of the whole run, behind the level that starts it.
function Select-Levels([object[]]$Levels) {
    $maps = @($Levels | ForEach-Object { $_.Map })
    $first = if ($From) { [array]::IndexOf($maps, $From) } else { 0 }
    $last = if ($To) { [array]::LastIndexOf($maps, $To) } else { $maps.Count - 1 }
    if ($first -lt 0 -or $last -lt $first) { throw "no such part of the run: from '$From' to '$To'" }

    if ($first -gt 0) { New-Level 'mp_coop_start' @("changelevel $($maps[$first])") }
    $Levels[$first..$last]
}

if ($Part -and ($From -or $To)) { Write-Error '-Part, or -From and -To, not both' -ErrorAction Continue; exit 2 }
$category = if ($Part) { "coop_$Part" } else { 'coop_amc' }
$levels = @(if ($Part) { Get-Course ([int]$Part.Substring(1)) } else { Select-Levels @(Get-WholeRun) })
$finishes = -not $To -or $To -eq $lastLevel

# -- the two scripts --

# every level load, a few seconds of each level, and a minute and a half for the start.
$trouble = [math]::Max($Cut, $HostHitch)
$limit = [int](90 + (40 + $trouble + $SlowLoad) * $levels.Count)

# what both do in a level: wait for it, look at the run, and at the run again once the level ended.
function Get-LevelSteps([int]$Number, $Level, [bool]$IsHost) {
    $name = "$Number $($Level.Map)"
    $isLast = $Number -eq $levels.Count
    $ends = $Level.EndedBy -eq $(if ($IsHost) { 'host' } else { 'guest' })

    'p2sr_wait_event coop_level_resume 120'

    # the run starts with the players' way into the course, which the intro's movie holds up.
    if ($Level.Map -eq 'mp_coop_start' -and $IsHost) { 'ent_fire teleport_start Enable' }

    # who ends the level is the later one: the other has looked by then.
    "p2sr_wait_seconds $($Level.Seconds + [int]$ends)"
    "p2sr_expect_state map $($Level.Map)"
    'p2sr_expect_state partner 1'
    'p2sr_expect_state match_session 0'
    "echo [route] playing $name"
    'p2sr_status'

    if ($trouble -and $Number -gt 1) {
        if ($Cut -and $IsHost) { "echo p2sr_coop_cut $Cut" }
        if ($HostHitch -and $IsHost) { "echo p2sr_coop_hold $HostHitch" }
        "p2sr_wait_seconds $($trouble + 4 + [int]$ends)"
        "echo [route] after trouble in $name"
        'p2sr_status'
    }

    if ($ends) { $Level.Ending }
    if ($isLast -and $finishes) { Get-FinishSteps $Level $IsHost } else { "p2sr_wait_event $($Level.Seen) 60" }

    "echo [route] ended $name"
    'p2sr_status'

    if (-not $isLast) {
        if ($SlowLoad -and -not $IsHost) {
            if ($Level.Seen -eq 'coop_level_transition') { 'p2sr_wait_event level_end 60' }
            "echo p2sr_coop_hold $SlowLoad"
        }

        'p2sr_wait_event map_loaded 120'
    } elseif ($finishes -and $HostLeaves -lt 0) {
        Get-RestartSteps $IsHost
    }
}

# the run's finish, and a few seconds for the guest to hear of it.
function Get-FinishSteps($Level, [bool]$IsHost) {
    if ($HostLeaves -ge 0) {
        if (-not $IsHost) { "p2sr_wait_seconds $($HostLeaves + 25)"; return }

        'p2sr_wait_event timer_finish 60'
        if ($HostLeaves) { "p2sr_wait_seconds $HostLeaves" }
        'disconnect'
        'p2sr_wait_seconds 5'
        return
    }

    if ($Level.Map -eq $lastLevel) {
        if ($IsHost) { 'p2sr_wait_event timer_finish 60' }
        "p2sr_wait_seconds $(if ($IsHost) { 5 } else { 10 })"
        return
    }

    # every course but the last ends as the hub loads.
    'p2sr_wait_event coop_level_transition 60'
    'p2sr_wait_event map_loaded 120'
    'p2sr_wait_event coop_level_resume 120'
    'p2sr_wait_seconds 5'
}

# after the finish the guest asks for a new run. that resets the progress first, which the game refuses without a match
# session, so on an account with finished maps the run doesn't start again: what counts is that the host heard it. on any
# other the first level loads, and a game knows its partner again only once both are in it.
function Get-RestartSteps([bool]$IsHost) {
    # the key asks about cheats first.
    if ($IsHost) { 'sv_cheats 0' }
    'p2sr_wait_seconds 3'
    'p2sr_expect_state match_session 0'

    if (-not $IsHost) { 'p2sr_restart' }
    "p2sr_wait_seconds $(if ($IsHost) { 25 } else { 20 })"
    'echo [route] asked'
    'p2sr_status'

    # the host still looks.
    if (-not $IsHost) { 'p2sr_wait_seconds 8' }
}

function Get-Script([bool]$IsHost) {
    "p2sr_time_limit $limit"
    'p2sr_wait_seconds 3'
    'p2sr_debug_events 1'
    'net_usesocketsforloopback 1'

    if ($IsHost) {
        'sv_allow_lobby_connect_only 0'
        'sv_lan 1'
        'sv_cheats 1'
        "map $($levels[0].Map)"
        'p2sr_wait_event map_loaded 120'
        'echo p2sr_coop_host_ready'
    } else {
        "connect 127.0.0.1:$Port"
        'p2sr_wait_event map_loaded 120'
    }

    for ($number = 1; $number -le $levels.Count; ++$number) { Get-LevelSteps $number $levels[$number - 1] $IsHost }
    'p2sr_pass'
}

# -- the run --

$folder = Join-Path ([IO.Path]::GetTempPath()) ('p2sr-coop-amc-route-' + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Force -Path $folder | Out-Null
$hostScript = Join-Path $folder 'host.cfg'
$guestScript = Join-Path $folder 'guest.cfg'
[IO.File]::WriteAllLines($hostScript, [string[]]@(Get-Script $true))
[IO.File]::WriteAllLines($guestScript, [string[]]@(Get-Script $false))

$arguments = @{
    HostScript     = $hostScript
    GuestScript    = $guestScript
    HostSettings   = @("fullgame_category = $category") + $Settings
    # back at the menu the guest's own category shows again.
    GuestSettings  = @("fullgame_category = $category") + $Settings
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
    if ($line -match '^(PASS|FAIL|a game crashed|[\d:.]+ (host|guest): )') { Write-Host $line }
    if ($line -match '^(host|guest) user data kept in (.+)$') { $data[$Matches[1]] = $Matches[2].Trim() }
}

# -- what both saw --

$failed = $false
$ticksASecond = 60

# what a side was told in its run, and behind which mark.
function Get-Messages([string]$Side) {
    $mark = 'the start'
    foreach ($line in Get-Content -LiteralPath (Join-Path $data[$Side] 'logs/console.log') -Encoding UTF8) {
        if ($line -match '^\[route\] (.+?)\s*$') { $mark = $Matches[1] }
        if ($line -match '^\[p2sr\] message: (.+)$') { @{ Mark = $mark; Text = $Matches[1] } }
    }
}

# when a side's levels resumed, one after the other.
function Get-Resumes([string]$Side) {
    foreach ($line in Get-Content -LiteralPath (Join-Path $data[$Side] 'logs/p2sr.log') -Encoding UTF8) {
        if ($line -match '^(\S+) \[p2sr\] test: saw coop_level_resume') { [timespan]$Matches[1] }
    }
}

# a side's run at each mark of its script, as "playing 3" or "ended 3", and when that was.
function Get-Marks([string]$Side) {
    $marks = @{}
    $mark = ''
    foreach ($line in Get-Content -LiteralPath (Join-Path $data[$Side] 'logs/console.log') -Encoding UTF8) {
        if ($line -match '^\[route\] ((?:playing|ended) \d+|after trouble in \d+|asked)') {
            $mark = $Matches[1]
            $marks[$mark] = @{ Run = ''; Ticks = 0; Splits = ''; Restarts = ''; At = [timespan]::Zero }
        } elseif ($mark -and $line -match 'fullgame: .* \((\w+)\)(?:, start [\w ]+)?, ([\w ]+), \S+ \((\d+) ticks\), (.+), split per') {
            $marks[$mark].Run = "$($Matches[1]) $($Matches[2])"
            $marks[$mark].Ticks = [int]$Matches[3]
            $marks[$mark].Splits = $Matches[4]
            $marks[$mark].Skipped = $line -match 'skipped a map'
            $marks[$mark].Reconnected = $line -match ', reconnected'
        } elseif ($mark -and $line -match 'coop restart: .*, (\d+) (taken|asked)') {
            $marks[$mark].Restarts = $Matches[1]
        }
    }

    # the client's own log has the time of every line.
    foreach ($line in Get-Content -LiteralPath (Join-Path $data[$Side] 'logs/p2sr.log') -Encoding UTF8) {
        if ($line -match '^(\S+) \[p2sr\] test: echo \[route\] ((?:playing|ended|after trouble in) \d+)') { $marks[$Matches[2]].At = [timespan]$Matches[1] }
    }
    return $marks
}

# whether both show the same run at a mark. they look at it at different times, and a level's time is counted in ticks.
function Test-SameRun([string]$Mark, [string]$Map, [bool]$IsFinish) {
    $ours = $onHost[$Mark]
    $theirs = $onGuest[$Mark]
    if (-not $ours -or -not $theirs) {
        $missing = @(if (-not $ours) { 'host' }; if (-not $theirs) { 'guest' }) -join ' and '
        Test-Check "$Mark, $Map" $false "the $missing never came here"
        return
    }

    $apart = ($ours.Ticks - $theirs.Ticks) / $ticksASecond
    if ($Mark -notlike 'ended *') { $apart -= ($ours.At - $theirs.At).TotalSeconds }

    $same = $ours.Run -eq $theirs.Run -and $ours.Splits -eq $theirs.Splits
    $close = if ($IsFinish) { $apart -eq 0 } else { [math]::Abs($apart) -le 0.3 }

    # a guest who lost the host at once has the time its own game saw the level end at, which is later on a bad line.
    if ($IsFinish -and $HostLeaves -ge 0) {
        $same = $ours.Run -eq $theirs.Run -and ($ours.Splits -replace ' at .*') -eq ($theirs.Splits -replace ' at .*')
        $close = $apart -le 0 -and $apart -ge -1
    }
    $reading = "$($ours.Run), $($ours.Ticks) ticks, $($ours.Splits), $($apart.ToString('0.000', [cultureinfo]::InvariantCulture)) s apart"
    if (-not $same) { $reading += "; the guest: $($theirs.Run), $($theirs.Ticks) ticks, $($theirs.Splits)" }
    Test-Reading "$Mark, $Map" ($same -and $close) $reading
}

# the run's demos of a side: the map each was recorded in and its run ids.
function Get-RunDemos([string]$Side) {
    $files = @(Get-ChildItem -Path (Join-Path $data[$Side] "demos/fullgame/$category/*/*.dem") -ErrorAction SilentlyContinue | Sort-Object FullName)
    foreach ($file in $files) {
        # the map's name is the third text of the header, after 16 bytes, each 260 long.
        $header = New-Object byte[] 1072
        $stream = [IO.File]::OpenRead($file.FullName)
        try { $null = $stream.Read($header, 0, $header.Length) } finally { $stream.Dispose() }
        $map = [Text.Encoding]::ASCII.GetString($header, 536, 260).Split([char]0)[0]
        $ids = (Get-Matches (Get-DemoReport $validator $file.FullName) ': run id (\w+)') | Select-Object -Unique
        @{ Map = $map; Ids = @($ids) }
    }
}

Test-Check 'both scripts ran to their end' $passed 'the line above says where'
$onHost = Get-Marks 'host'
$onGuest = Get-Marks 'guest'

for ($number = 1; $number -le $levels.Count; ++$number) {
    $level = $levels[$number - 1]
    Test-SameRun "playing $number" $level.Map $false
    if ($trouble -and $number -gt 1) { Test-SameRun "after trouble in $number" $level.Map $false }
    Test-SameRun "ended $number" $level.Map ($finishes -and $number -eq $levels.Count)
}

# both get the level at the same moment, but for what the line takes.
$resumesOnHost = @(Get-Resumes 'host')
$resumesOnGuest = @(Get-Resumes 'guest')
for ($number = 1; $number -le [math]::Min($resumesOnHost.Count, $resumesOnGuest.Count); ++$number) {
    $late = ($resumesOnGuest[$number - 1] - $resumesOnHost[$number - 1]).TotalSeconds
    Test-Reading "resume $number is at the same moment for both" ([math]::Abs($late) -le 1 + 2 * $Lag / 1000) "the guest $($late.ToString('0.000', [cultureinfo]::InvariantCulture)) s later"
}

# nothing goes wrong in this run, so nobody is told that something did. ent_fire needs the cheats, and the last Restart's
# reset is told to the guest, or the host when the game refuses it.
$expectedMessages = @(
    "This run doesn't count: cheats were on"
    'Coop progress reset for both of you'
    "Run didn't restart. Progress still shows completed maps. Reset progress and try again"
)
foreach ($side in 'host', 'guest') {
    $told = @(Get-Messages $side | Where-Object { $expectedMessages -notcontains $_.Text } | ForEach-Object { "$($_.Mark): $($_.Text)" })
    Test-Reading "the $side is told nothing" (-not $told.Count) "$($told.Count) messages$(if ($told.Count) { ': ' })$($told -join '; ')"
}

if ($finishes) {
    $finish = "ended $($levels.Count)"
    $ends = @($onHost[$finish], $onGuest[$finish] | Where-Object { $_ })
    Test-Check 'both finished the run' ($ends.Count -eq 2 -and -not @($ends | Where-Object { $_.Run -notlike '* finished' }).Count) 'above'
    if (-not $From) { Test-Check 'no map was skipped' (-not @($ends | Where-Object { $_.Skipped }).Count) 'above' }
    Test-Check 'no level counts as a reconnect' (-not @($ends | Where-Object { $_.Reconnected }).Count) 'above'
}

if ($finishes -and $HostLeaves -lt 0) {
    $asked = if ($onGuest['asked']) { $onGuest['asked'].Restarts }
    $taken = if ($onHost['asked']) { $onHost['asked'].Restarts }
    Test-Reading "the host took the guest's Restart" ($asked -eq '1' -and $taken -eq '1') "asked $asked, taken $taken"
}

# a part that doesn't finish is a run that was reset, whose demos are kept the same way.
$validator = Join-Path $(if ($Build) { $Build } else { Get-BuildFolder }) "demo_validator$(if ($env:OS -eq 'Windows_NT') { '.exe' })"
$visits = @($levels | ForEach-Object { $_.Map })
$ids = @()
foreach ($side in 'host', 'guest') {
    # after the run's own come the hub's, where a course ends, and that of the run which Restart began.
    $demos = @(Get-RunDemos $side | Select-Object -First $visits.Count)
    $maps = @($demos | ForEach-Object { $_.Map })
    Test-Reading "the $side has a demo of each level" (($maps -join ' ') -eq ($visits -join ' ')) "$($maps.Count) demos, $($visits.Count) levels"
    Test-Check "the $side's demos name their run" (-not @($demos | Where-Object { $_.Ids.Count -ne 1 }).Count) 'one has no run id, or several'
    $ids += @($demos | ForEach-Object { $_.Ids })
}
Test-Reading 'all demos are of one run' (@($ids | Select-Object -Unique).Count -eq 1) ((@($ids | Select-Object -Unique)) -join ', ')

Remove-Item -LiteralPath $folder -Recurse -Force
if ($KeepData) { Write-Host "user data kept in $($data['host']) and $($data['guest'])" }
else { $data.Values | ForEach-Object { Remove-Item -LiteralPath $_ -Recurse -Force -ErrorAction Continue } }

Write-Host $(if ($failed) { 'FAIL' } else { 'PASS' })
exit [int]$failed

#!/usr/bin/env pwsh
# A full run with a recorded partner (docs/recorded_partner.md, "The session"),
# one hidden game for each part:
#
#   doors, course4, third   a start at Doors, at Course 4's first level and at
#                           its third one, once as each robot in turn
#   skip                    the Hub 5 skip
#   course                  the Calibration Course, the first hub and Course 1
#                           to its last exit
#   again                   a savestate and both restarts
#   practice                a start at Doors from the Practice screen out of
#                           challenge mode, then Select chamber: Escape, the
#                           next levels with the partner, and one without
#   screen                  a start at Course 1 from the client's own screens
#   lobby                   a coop lobby, an invite and a match session end the
#                           run and leave its map first; none of them is real
#
# Each part also checks that no run was timed or stored (python reads the
# run history), that the saved coop values are what they were, and that no file of the game's folder changed. So nobody may
# play or update the game on this computer meanwhile.
#
# -Demos is a partner_sets folder with the run's demos, as the client's own
# download makes it (<run>/<demo>.dem). They are linked or copied from there:
# nothing is downloaded. Exit code 0 when every check passed.
#
#   pwsh tests/game/amc_session.ps1 -Demos <folder> [-Only doors,skip]
param(
    [Parameter(Mandatory = $true)][string]$Demos,
    [string[]]$Only = @(),
    [string]$Build = '',
    [string]$Game = ''
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
. (Join-Path $repo 'scripts/lib/test_checks.ps1')
. (Join-Path $repo 'scripts/lib/game_process.ps1')
. (Join-Path $repo 'scripts/lib/test_settings.ps1')

if (-not $Game) { $Game = Find-GameRoot }
$Demos = (Resolve-Path -LiteralPath $Demos).Path
$folder = Join-Path ([IO.Path]::GetTempPath()) ('p2sr-amc-session-' + [guid]::NewGuid().ToString('N'))
$failed = $false

# the partner on its run, or standing for something of it.
$plays = '^\[p2sr\]   partner body: (on track|stands|comes back)'

# -- what a part needs, and what it leaves --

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

# each file of the game's folder with its size and time, but the one the game writes itself.
function Get-GameFiles {
    $own = Join-Path $Game 'steam_appid.txt'
    Get-ChildItem -LiteralPath $Game -Recurse -File -Force |
        Where-Object { $_.FullName -ne $own } |
        ForEach-Object { "$($_.FullName) $($_.Length) $($_.LastWriteTimeUtc.Ticks)" }
}

# the account's saved coop maps and taunts, as a script printed them behind a marker.
function Get-Saved([string[]]$Lines, [string]$Marker) {
    $at = [array]::IndexOf($Lines, $Marker)
    if ($at -lt 0) { return }
    $Lines[$at..($Lines.Count - 1)] | Where-Object { $_ -match '^\[p2sr\] saved MP\.' } | Select-Object -First 200
}

# runs a script with its words replaced; the lines of its console.log.
function Get-PartLog([string]$Part, [string]$Script, [hashtable]$Words = @{}, [int]$Minutes = 15) {
    $data = Join-Path $folder $Part
    New-Item -ItemType Directory -Force -Path $data | Out-Null
    Copy-Demos $data

    # the saved values at the menu, before anything loads, and once more at the end.
    $text = [IO.File]::ReadAllText((Join-Path $PSScriptRoot $Script))
    foreach ($word in $Words.Keys) { $text = $text -creplace "\b$word\b", $Words[$word] }
    $text = [regex]::new('(?m)^p2sr_wait_seconds \d+\r?$').Replace($text, "`$0`necho MARK saved before`np2sr_coop_lobby saved", 1)
    $text = $text -creplace '(?m)^p2sr_pass\r?$', "echo MARK saved after`np2sr_coop_lobby saved`np2sr_status`np2sr_pass"
    $path = Join-Path $folder "$Part.cfg"
    [IO.File]::WriteAllText($path, $text, [Text.Encoding]::ASCII)

    $before = @(Get-GameFiles)
    $arguments = @{ Script = $path; DataFolder = $data; TimeoutSeconds = 60 * $Minutes; Game = $Game }
    if ($Build) { $arguments.Build = $Build }
    if ($Part -eq 'again') { $arguments.InstantSavestates = $true }
    # at the game's own speed a course takes longer than a test may.
    if ($Part -eq 'course') { $arguments.Fast = $true }
    & (Join-Path $repo 'scripts/game_test.ps1') @arguments 6>&1 | ForEach-Object { Write-Host "$_" }
    Test-Check "${Part}: the game test ran to its end" ($LASTEXITCODE -eq 0) "see $data"

    $changed = @(Compare-Object $before @(Get-GameFiles) | ForEach-Object { $_.InputObject })
    Test-Reading "${Part}: the game's folder is as before" ($changed.Count -eq 0) ($changed | Select-Object -First 5)

    $console = Join-Path $data 'logs/console.log'
    if (-not (Test-Path -LiteralPath $console)) { return }
    Get-Content -LiteralPath $console -Encoding UTF8 | ForEach-Object { $_.TrimEnd() }
}

# -- the checks --

# a practice run is timed by nobody, and nothing of it reaches the account.
function Test-Practice([string]$Part, [string[]]$Lines) {
    $timers = @($Lines | Where-Object { $_ -match '^\[p2sr\]   fullgame: .+ \(\d+ ticks\)' })
    $running = @($timers | Where-Object { $_ -notmatch ', idle, ' })
    Test-Reading "${Part}: no fullgame run" ($timers.Count -gt 0 -and $running.Count -eq 0) "$($timers.Count) readings"

    $finished = @($Lines | Where-Object { $_ -match '^\[p2sr\] run finished|event cm_timer_start' })
    Test-Reading "${Part}: no run was timed" ($Lines.Count -gt 0 -and $finished.Count -eq 0) "$($finished.Count) lines"

    $history = Join-Path (Join-Path $folder $Part) 'history.db'
    $query = 'import sqlite3, sys; print(sqlite3.connect(sys.argv[1]).execute(''select count(*) from attempts'').fetchone()[0])'
    $stored = if (Test-Path -LiteralPath $history) { "$(& python -c $query $history)" } else { 'no run history' }
    Test-Reading "${Part}: no run was stored" ($stored -eq '0') "$stored stored"

    $before = @(Get-Saved $Lines 'MARK saved before')
    $after = @(Get-Saved $Lines 'MARK saved after')
    $half = [math]::Min($before.Count, $after.Count)
    $same = $half -gt 0 -and (($before | Select-Object -First $half) -join "`n") -ceq (($after | Select-Object -First $half) -join "`n")
    Test-Reading "${Part}: the saved coop values are as before" $same "$half values"
}

# behind each marker the partner plays, in the level and visit named.
function Test-Plays([string]$Part, [string[]]$Lines, [string]$Marker, [string]$Map, [int]$Visit = 0) {
    $log = $Lines -join "`n"
    $body = Get-After $log $Marker "(?m)$plays.*$"
    $level = Get-After $log $Marker '(?m)^\[p2sr\]   full run with a partner: (\S+), visit (\d+), partner ([^,]+)'
    $shown = if ($level) { $level.Value } else { 'no status' }
    $right = $level -and $level.Groups[1].Value -eq $Map -and $level.Groups[2].Value -eq "$Visit" -and
    $level.Groups[3].Value -eq 'in play'
    Test-Reading "${Part}: the partner plays ($Marker)" ($body -and $right) $shown
}

# the levels that got a partner, in their order, as "<map> <visit>".
function Test-Levels([string]$Part, [string[]]$Lines, [string[]]$Expected) {
    $levels = @(
        $Lines | Where-Object { $_ -match '^\[p2sr\] partner_session: (\S+), visit (\d+), has its partner$' } |
            ForEach-Object { "$($Matches[1]) $($Matches[2])" }
    )
    Test-Reading "${Part}: each level got its own run" (($levels -join ', ') -eq ($Expected -join ', ')) ($levels -join ', ')
}

# each level but the last let the partner go before it changed.
function Test-Ends([string]$Part, [string[]]$Lines, [string[]]$Maps) {
    foreach ($map in $Maps) {
        $ends = @($Lines | Where-Object { $_ -match "^\[p2sr\] recorded_partner: $map is over at server tick" })
        Test-Reading "${Part}: $map let the partner go once" ($ends.Count -eq 1) ($ends | Select-Object -First 1)
    }
}

# -- the parts --

function Test-Start([string]$Part, [string]$Map, [string]$Robot) {
    $lines = @(Get-PartLog $Part 'amc_session_start.cfg' @{ MAP = $Map; ROBOT = $Robot })
    Test-Levels $Part $lines @("$Map 0")
    Test-Plays $Part $lines 'MARK running' $Map
    Test-Plays $Part $lines 'MARK later' $Map
    Test-Practice $Part $lines
}

function Test-Screen {
    Write-TestSettings (Join-Path $folder 'screen') 'fullgame_category = "coop_amc"'
    $lines = @(Get-PartLog 'screen' 'amc_session_screen.cfg')
    Test-Levels 'screen' $lines @('mp_coop_doors 0')
    Test-Plays 'screen' $lines 'MARK running' 'mp_coop_doors'
    Test-Plays 'screen' $lines 'MARK later' 'mp_coop_doors'
    $started = @($lines | Where-Object { $_ -match 'a full run from mp_coop_doors, the player is orange$' })
    Test-Reading 'screen: it started as Orange' ($started.Count -eq 1) "$($started.Count) times"
    Test-Practice 'screen' $lines
}

function Test-Skip {
    $lines = @(Get-PartLog 'skip' 'amc_session_hub_skip.cfg')
    $levels = 'mp_coop_start 0', 'mp_coop_tbeam_end 0', 'mp_coop_lobby_3 5', 'mp_coop_lobby_3 6'
    Test-Levels 'skip' $lines $levels
    Test-Plays 'skip' $lines 'MARK sixth' 'mp_coop_lobby_3' 6
    Test-Practice 'skip' $lines
}

function Test-Course {
    $lines = @(Get-PartLog 'course' 'amc_session_course.cfg' -Minutes 25)
    $course = 'doors', 'race_2', 'laser_2', 'rat_maze', 'laser_crusher', 'teambts' | ForEach-Object { "mp_coop_$_" }
    Test-Levels 'course' $lines (@('mp_coop_start 0', 'mp_coop_lobby_3 1') + @($course | ForEach-Object { "$_ 0" }) + 'mp_coop_lobby_3 2')
    Test-Ends 'course' $lines (@('mp_coop_start', 'mp_coop_lobby_3') + $course)
    $cleared = @($lines | Where-Object { $_ -eq '[p2sr] partner_session: glados_spoken_flags2 cleared' })
    Test-Reading 'course: the reveals are unsaid once' ($cleared.Count -eq 1) "$($cleared.Count) times"
    Test-Plays 'course' $lines 'MARK doors' 'mp_coop_doors'

    # the last exit blows both robots up.
    $died = @($lines | Where-Object { $_ -match "its robot died after the level's end$" })
    Test-Reading "course: the last exit got the partner's robot too" ($died.Count -eq 1) "$($died.Count) times"
    Test-Plays 'course' $lines 'MARK ended' 'mp_coop_lobby_3' 2
    Test-Practice 'course' $lines
}

function Test-Again {
    $lines = @(Get-PartLog 'again' 'amc_session_again.cfg')
    Test-Levels 'again' $lines @('mp_coop_doors 0')
    foreach ($marker in 'MARK loaded', 'MARK restarted', 'MARK reloaded') {
        Test-Plays 'again' $lines $marker 'mp_coop_doors'
    }
    Test-Practice 'again' $lines
}

function Test-PracticeScreen {
    Write-TestSettings (Join-Path $folder 'practice') @('practice.last_map = "mp_coop_doors"',
        'practice.challenge_mode = 0', 'practice.with_partner = 1')
    $lines = @(Get-PartLog 'practice' 'amc_session_practice.cfg')
    Test-Levels 'practice' $lines 'mp_coop_doors 0', 'mp_coop_laser_2 0'
    foreach ($marker in 'MARK running', 'MARK left') {
        Test-Plays 'practice' $lines $marker 'mp_coop_doors'
    }
    Test-Plays 'practice' $lines 'MARK picked' 'mp_coop_laser_2'

    $lists = @($lines | Where-Object { $_ -match 'ui probe\s+practice isn.t open' })
    Test-Reading 'practice: Select chamber is the Practice screen each time' ($lists.Count -eq 0) "$($lists.Count) times not"
    $starts = @($lines | Where-Object { $_ -match 'partner_session: a full run from' })
    Test-Reading 'practice: the pick stays in the session' ($starts.Count -eq 1) "$($starts.Count) sessions"
    $alone = @($lines | Select-Object -Skip ([array]::IndexOf($lines, 'MARK alone')) | Where-Object { $_ -match $plays })
    Test-Reading 'practice: None plays without the partner' ($alone.Count -eq 0) "$($alone.Count) readings"
    Test-Practice 'practice' $lines
}

function Test-Lobby {
    $lines = @(Get-PartLog 'lobby' 'amc_session_lobby.cfg')
    $log = $lines -join "`n"
    $over = '\[p2sr\] partner_session: the full run is over'
    $expected = [ordered]@{
        'MARK lobby'   = "$over[\s\S]*?\[p2sr\] test: a lobby on mp_coop_doors would open now"
        'MARK invite'  = "$over[\s\S]*?\[p2sr\] test: an invite would be accepted now"
        'MARK session' = "$over"
    }
    foreach ($marker in $expected.Keys) {
        $found = Get-After $log $marker $expected[$marker]
        Test-Reading "lobby: the run ends first ($marker)" ([bool]$found) "$(if ($found) { 'in order' } else { 'not found' })"
    }

    $opened = @($lines | Where-Object { $_ -match '^\[p2sr\] test: (a lobby|an invite)' })
    Test-Reading 'lobby: each opened once' ($opened.Count -eq 2) "$($opened.Count) times"
    Test-Practice 'lobby' $lines
}

$parts = [ordered]@{
    doors       = { Test-Start 'doors' 'mp_coop_doors' 'blue' }
    course4     = { Test-Start 'course4' 'mp_coop_tbeam_redirect' 'orange' }
    third       = { Test-Start 'third' 'mp_coop_tbeam_catch_grind_1' 'blue' }
    skip        = { Test-Skip }
    course      = { Test-Course }
    again       = { Test-Again }
    practice    = { Test-PracticeScreen }
    screen      = { Test-Screen }
    lobby       = { Test-Lobby }
}

# from another shell a list comes as one text.
$Only = @($Only | ForEach-Object { $_ -split ',' } | Where-Object { $_ })
$unknown = @($Only | Where-Object { $_ -notin $parts.Keys })
if ($unknown.Count -gt 0) { Write-Error "no such part: $($unknown -join ', ')" -ErrorAction Continue; exit 2 }

New-Item -ItemType Directory -Force -Path $folder | Out-Null
foreach ($part in $parts.Keys) {
    if ($Only.Count -eq 0 -or $part -in $Only) { & $parts[$part] }
}

# the demos' copies go; the logs say what happened.
Get-ChildItem -LiteralPath $folder -Directory |
    ForEach-Object { Join-Path $_.FullName 'partner_sets' } |
    Where-Object { Test-Path -LiteralPath $_ } |
    ForEach-Object { Remove-Item -LiteralPath $_ -Recurse -Force }

Write-Host "$(if ($failed) { 'FAIL' } else { 'PASS' }) (logs kept in $folder)"
exit $(if ($failed) { 1 } else { 0 })

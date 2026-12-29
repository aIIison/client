#!/usr/bin/env pwsh
# The one-click restart and instant savestates for one game, hidden, in three
# starts of the game. Exit code 0 when every check holds, 2 when it cannot run.
#
#   powershell -File tests/game/game_restart.ps1 [-Splitscreen] [-BackToRuns]
# -Splitscreen and -BackToRuns: see "The three starts" below.
param(
    [string]$Build = '',
    [string]$Game = '',
    [int]$TimeoutSeconds = 600,
    [switch]$Splitscreen,
    [switch]$BackToRuns,
    [switch]$KeepData
)

# The three starts, which share one user data folder:
#   1. a default start, which the boot step doesn't ask about: no instant
#      savestate hook, tier0's allocator untouched (p2sr_status), a
#      savestate only says what it needs; then Restart with instant
#      savestates on sp_a1_intro3 in Practice mode;
#   2. the start p2sr.exe makes once the first has closed, which doesn't ask
#      either: back on sp_a1_intro3 in Practice mode with instant savestates,
#      the badge not legal, a savestate saves and loads; then the game quits;
#   3. a new launch, which asks: the test's answer (P2SR_INSTANT_ANSWER,
#      without) stands in for the dialog, and the game starts without them,
#      untouched again.
# Starts 1 and 2 run the script the last one named (p2sr_test_restart).
# Every restart is one screen: the switching screen, the cover window p2sr
# shows while the games swap, the boot screen that goes on with its bar and
# closes it, and in Practice the players back where they stood.
#   -Splitscreen: the same in a split screen game on mp_coop_doors, both
#                 players coming back.
#   -BackToRuns:  start 2 restarts for runs instead of quitting, and start 3
#                 is that restart's: on the map's start in run mode, without
#                 instant savestates (the launch that asks isn't run then).
# With the startup film next to the build (splash/, p2sr_splash) it goes on
# over the restart instead: no switching screen, no cover window, and the
# level waits until the film is over.
# The settings start 1 changes right before its restart and start 2 right
# before it quits are in settings.ini afterwards. Start 1 stays in the map
# until the client has loaded its Settings pages ahead, as in a real session,
# and the first game is gone soon after its engine has ended. Every game stops
# the client to the end, start 3 too, which never loads a map.
# On Windows the starts stay on a desktop of their own (the default), which
# the p2sr.exe a restart starts inherits. On Linux starts 1 and 2 share an
# Xvfb of the test's own. The cover is a process of its own there, which has
# to be gone once the boot screen has closed it: Steam would count it as the
# game. The film needs a compositor on that Xvfb, picom or xcompmgr: without
# one installed it isn't expected, and the cover is.

$ErrorActionPreference = 'Stop'
$onWindows = ($PSVersionTable.PSEdition -eq 'Desktop') -or $IsWindows
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
. (Join-Path $repo 'scripts/lib/game_process.ps1')

if (-not $Build) { $Build = Get-BuildFolder }

$boot = (Resolve-Path -LiteralPath (Join-Path $Build $(if ($onWindows) { 'p2sr.exe' } else { 'p2sr' }))).Path
$filmPlayer = Join-Path $Build $(if ($onWindows) { 'p2sr_splash.exe' } else { 'p2sr_splash' })
$film = (Test-Path -Path (Join-Path $Build 'splash/film.*')) -and (Test-Path -LiteralPath $filmPlayer)
$compositor = if ($film -and -not $onWindows) { Find-Compositor } else { '' }
if ($film -and -not $onWindows -and -not $compositor) {
    Write-Host 'the build has the startup film, but there is no picom or xcompmgr to show it with: the cover is tested instead'
    $film = $false
}
if (-not $Game) {
    try { $Game = Find-GameRoot } catch { Write-Error 'Portal 2 not found; pass -Game <folder>.' -ErrorAction Continue; exit 2 }
}

$data = Join-Path ([IO.Path]::GetTempPath()) ('p2sr-test-data-' + [guid]::NewGuid().ToString('N'))
$logs = Join-Path $data 'logs'
New-Item -ItemType Directory -Force -Path $logs | Out-Null
Initialize-TestConfig -UserData $data -FpsMax 60
$scripts = @{}
foreach ($name in 'default', 'instant', 'runs', 'asked') { $scripts[$name] = Join-Path $data "$name.cfg" }

$map = if ($Splitscreen) { 'mp_coop_doors' } else { 'sp_a1_intro3' }
$start = if ($Splitscreen) { "ss_map $map" } else { "map $map" }
$common = @('p2sr_wait 30', 'p2sr_status')
$default = $common + @('p2sr_mode practice', $start, 'p2sr_wait_event level_start 180',
    "p2sr_expect_state map $map", 'p2sr_wait_seconds 10',
    'p2sr_save 1', 'p2sr_wait 10', 'p2sr_toggle feature_auto_restart',
    "p2sr_test_restart instant ""$($scripts.instant)""",
        'p2sr_wait_seconds 60', 'p2sr_fail the game did not restart')

# the resume file starts the map a few frames after the main menu shows.
$end = if ($BackToRuns) {
    @(
        "p2sr_test_restart runs ""$($scripts.runs)""", 'p2sr_wait_seconds 60',
            'p2sr_fail the game did not restart for runs'
    )
} else {
    @('quit')
}

$instant = @('p2sr_wait_event level_start 240', "p2sr_expect_state map $map", 'p2sr_wait 60', 'p2sr_status',
    'p2sr_save 1', 'p2sr_wait 60', 'p2sr_load 1', 'p2sr_wait 120',
    'p2sr_toggle feature_pb_ghost') + $end
$runs = @('p2sr_wait_event level_start 240', "p2sr_expect_state map $map", 'p2sr_wait 60', 'p2sr_status', 'p2sr_pass')
$asked = @('p2sr_wait 30', 'p2sr_status', 'p2sr_pass')
Set-Content -LiteralPath $scripts.default -Value ($default -join "`n") -Encoding ASCII
Set-Content -LiteralPath $scripts.instant -Value ($instant -join "`n") -Encoding ASCII
Set-Content -LiteralPath $scripts.runs -Value ($runs -join "`n") -Encoding ASCII
Set-Content -LiteralPath $scripts.asked -Value ($asked -join "`n") -Encoding ASCII

# no start of this test may wait on the boot step's question: start 3's
# answer, which start 1 and the restart's start (never asked) inherit.
$answer = @{ P2SR_INSTANT_ANSWER = 'without' }
if ($film) { $answer.P2SR_STARTUP_FILM = '1' }
$markFile = Join-Path $data 'instant_savestates_ran'

# every p2sr.exe of this build: the restarts' too. The build is this
# checkout's own, so none of them is the player's. On Linux p2sr execs the
# game, so its processes are the ones with this test's own data folder on
# their command line.
function Get-BuildProcesses {
    if ($onWindows) {
        return @(
            Get-CimInstance Win32_Process -Filter "Name = 'p2sr.exe'" |
                Where-Object { $_.ExecutablePath -eq $boot } |
                ForEach-Object { [int]$_.ProcessId }
        )
    }
    @(& pgrep -f -- "p2sr_data $data" | ForEach-Object { [int]$_ })
}

# the cover's process on Linux: once p2sr itself has become the game, what still
# runs the file p2sr is the cover.
function Get-CoverProcesses {
    @(Get-BuildProcesses | Where-Object { (& readlink "/proc/$_/exe") -like '*/p2sr' })
}

if ((Get-BuildProcesses).Count) { Write-Host "a p2sr.exe of $Build runs already"; exit 2 }

$job = 'game-restart-' + [guid]::NewGuid().ToString('N').Substring(0, 8)
$started = $null
$display = $null
$result = $null
$seen = @{}
$coverSeen = $false
$coversLeft = $null
$failures = 0
try {
    if (-not $onWindows) { $display = Start-HiddenDisplay $compositor }
    $started = Start-BackgroundGame -GameRoot $Game -Boot $boot -ArgumentList @(
        '-p2sr_data', $data, '-p2sr_test', $scripts.default
    ) -Job $job -Environment $answer -Display $display
    Write-Host "started Portal 2 (pid $($started.Root)), hidden on a desktop of its own"

    # each restart line, timed as it first shows in either log.
    $split = if ($Splitscreen) { ', split screen' } else { '' }
    $becomesGame = 'instant savestates: this start as the restart''s resume file says \(a restart never asks\)'
    $closed = 'restart: the boot screen is on screen; the cover window closed'
    $coverLines = @('restart: the cover shows; this game quits',
        'restart: the cover window shows the last frame of the game before', $closed)
    if ($film) { $coverLines = @('restart: the startup film covers this game', "startup film: $map is ready under it") }
    $marks = @('instant savestates: this start without them \(the last game ran without them\)',
        'restart: p2sr \(process \d+\) starts the game again with',
        $becomesGame,
            "restart: resumed $map in practice mode$split, instant savestates on",
            'restart: the players are back where they were') + $coverLines
    if (-not $film) { $marks += 'restart: the switching screen is in; its frame is saved for the cover' }
    if ($BackToRuns) { $marks += "restart: resumed $map in run mode$split, instant savestates off" }
    $deadline = (Get-Date).AddSeconds($TimeoutSeconds)
    $test = Join-Path $logs 'test.log'

    # starts 1 and 2: note each restart line until the result, or both games are gone.
    while ((Get-Date) -lt $deadline) {
        foreach ($name in 'p2sr.previous.log', 'p2sr.log') {
            $path = Join-Path $logs $name
            if (-not (Test-Path -LiteralPath $path)) { continue }
            $text = Get-Content -LiteralPath $path -Raw -ErrorAction SilentlyContinue
            foreach ($mark in $marks) {
                if (-not $seen.ContainsKey($mark) -and $text -match $mark) { $seen[$mark] = Get-Date }
            }
        }

        # on Linux the cover is a process: there while it shows, gone right after the boot screen has closed it (a busy
        # PC gets 5 s).
        if (-not $onWindows -and $null -eq $coversLeft) {
            if ($seen.ContainsKey($closed)) {
                for ($try = 0; $try -lt 20 -and (Get-CoverProcesses).Count; $try++) { Start-Sleep -Milliseconds 250 }
                $coversLeft = (Get-CoverProcesses).Count
            } elseif ($seen.ContainsKey($becomesGame) -and (Get-CoverProcesses).Count) {
                $coverSeen = $true
            }
        }

        if (Test-Path -LiteralPath $test) {
            $pattern = if ($BackToRuns) { '\[p2sr\] test (PASS|FAIL)' } else { '\[p2sr\] test FAIL' }
            $final = Get-Content -LiteralPath $test | Where-Object { $_ -match $pattern } | Select-Object -Last 1
            if ($final) { $result = $final; break }
        }

        # the restart's start quits by itself.
        if ($seen.Count -ge 4 -and -not (Get-BuildProcesses).Count) {
            Start-Sleep -Seconds 5; if (-not (Get-BuildProcesses).Count) { break }
        }
        Start-Sleep -Milliseconds 250
    }
} finally {
    $console = if ($started) { Join-Path $started.Profile 'console.log' } else { '' }
    $lines = if ($console -and (Test-Path -LiteralPath $console)) {
        @(Get-Content -LiteralPath $console -Encoding UTF8)
    } else {
        @()
    }

    # the restarts' processes first, then the first one with its profile and desktop.
    foreach ($id in Get-BuildProcesses) {
        if (-not $started -or $id -ne $started.Root) { Stop-Process -Id $id -Force -ErrorAction SilentlyContinue }
    }
    if ($started) { Stop-BackgroundGame $started }
    if ($display) { Stop-HiddenDisplay $display }
}

# start 3: a new launch after the game with them, whose question the test answers.
$markLeft = Test-Path -LiteralPath $markFile
$askedLog = ''
if (-not $result -and -not $BackToRuns) {
    # start 2 may have written a PASS as it quit, which isn't start 3's.
    Remove-Item -LiteralPath $test -Force -ErrorAction SilentlyContinue
    $started = $null
    try {
        $started = Start-BackgroundGame -GameRoot $Game -Boot $boot -ArgumentList @(
            '-p2sr_data', $data, '-p2sr_test', $scripts.asked
        ) -Job "$job-asked" -Environment $answer
        Write-Host "started Portal 2 again (pid $($started.Root)) for the launch that asks"
        $deadline = (Get-Date).AddSeconds($TimeoutSeconds)
        while ((Get-Date) -lt $deadline -and -not $result) {
            if (Test-Path -LiteralPath $test) {
                $result = Get-Content -LiteralPath $test |
                    Where-Object { $_ -match '\[p2sr\] test (PASS|FAIL)' } |
                    Select-Object -Last 1
            }
            Start-Sleep -Milliseconds 250
        }

        # the test quits the game once it passes; its console log is whole then.
        $closing = (Get-Date).AddSeconds(30)
        while ((Get-BuildProcesses).Count -and (Get-Date) -lt $closing) { Start-Sleep -Milliseconds 250 }
    } finally {
        $console = if ($started) { Join-Path $started.Profile 'console.log' } else { '' }
        if ($console -and (Test-Path -LiteralPath $console)) {
            $lines += @(Get-Content -LiteralPath $console -Encoding UTF8)
        }
        if ($started) { Stop-BackgroundGame $started }
    }
    $askedLog = Get-Content -LiteralPath (Join-Path $logs 'p2sr.log') -Raw -ErrorAction SilentlyContinue
}

if ($KeepData -and $lines.Count) {
    Set-Content -LiteralPath (Join-Path $logs 'console.log') -Value $lines -Encoding UTF8
}

# the checks, over the console logs of every start.
function Test-Line([string]$pattern, [string]$what) {
    $hit = $lines | Where-Object { $_ -match $pattern } | Select-Object -First 1
    if ($hit) { Write-Host "ok: $what ($($hit.Trim()))" } else { Write-Host "FAIL: $what"; $script:failures++ }
}

Write-Host "result: $result"
if ($result -notmatch '\[p2sr\] test PASS') { $failures++ }

# the status line of a start without them. Windows reads tier0's allocator table too; on Linux nothing patches it.
$untouched = if ($onWindows) {
    'tier0''s allocator table: (\d+) of \1 slots are tier0''s own \(unpatched\)'
} else {
    'tier0''s allocator isn''t hooked'
}
$offLine = 'instant savestates: off this start \(not chosen\): none of their hooks is installed; ' + $untouched
Test-Line $offLine 'the default start has no hook and an untouched allocator'
Test-Line 'savestates need instant savestates' 'a savestate in the default start says what it needs'
Test-Line 'instant savestates: on this start, never legal' 'the second start has instant savestates'
Test-Line '- Instant savestates: the game started' 'the second start is not legal'
Test-Line 'savestate 1 saved \(' 'a savestate saves in the second start'
Test-Line 'savestate 1 loaded in' 'the savestate loads in the second start'
if (-not $BackToRuns) {
if ($markLeft) {
    Write-Host 'ok: the game with them left its mark'
} else {
    Write-Host 'FAIL: the game with them left no mark'; $failures++
}

if ($askedLog -match 'instant savestates: this start without them \(asked: the test''s answer\)') {
    Write-Host 'ok: the launch after it asks, and the answer starts it without them'
} else {
    Write-Host 'FAIL: the launch after the game with them did not ask'; $failures++
}

$off = @($lines | Where-Object { $_ -match $offLine }).Count
if ($off -ge 2) {
    Write-Host 'ok: the third start is without them again'
} else {
    Write-Host "FAIL: the third start is without them again ($off default status lines)"; $failures++
}

if (-not (Test-Path -LiteralPath $markFile)) {
    Write-Host 'ok: the start without them took the mark away'
} else {
    Write-Host 'FAIL: the mark is still there after a start without them'; $failures++
}
}

foreach ($line in $marks) {
    if (-not $seen.ContainsKey($line)) { Write-Host "FAIL: no '$line' in p2sr.log"; $failures++ }
}

# in the log of every start a restart made: the cover showed, and the boot screen's bar went on where the cover had moved
# it to. the saved picture has it at 8 %, and without a cover it begins below 2.
$restarted = if ($BackToRuns) { 'p2sr.previous.log', 'p2sr.log' } else { , 'p2sr.previous.log' }
foreach ($name in $restarted) {
    $text = Get-Content -LiteralPath (Join-Path $logs $name) -Raw -ErrorAction SilentlyContinue
    $missing = @($coverLines | Where-Object { $text -notmatch $_ })
    $bar = if ($text -match 'bar boot #0: \+\S+ (\d+)\.') { [int]$matches[1] } else { 0 }
    if ($film) {
        # the film's own line about each start.
        $shown = @(Get-Content -LiteralPath (Join-Path $logs 'splash.log') -ErrorAction SilentlyContinue)
        Write-Host "the startup film: $($shown -join '; ')"

        # each played to its end but the last, whose game the test closes: 222 pictures from where it left, and 60 more
        # each time it hung in the air (src/splash/film.h). the very last ones may have been skipped.
        $cut = @($shown | Select-Object -SkipLast 1 | Where-Object {
                $_ -notmatch '(\d+) pictures shown, (\d+) skipped, left at (\d+)' -or
                ([int]$matches[1] + [int]$matches[2] - [int]$matches[3]) % 60 -notin 39..42
            })
        if ($cut.Count) { Write-Host "FAIL: the startup film ended early: $($cut -join '; ')"; $failures++ }

        # a restart's says what it changes, a plain start's has nothing to say. the last one may not have come to its line.
        $texts = @($shown | ForEach-Object { if ($_ -match 'with its text') { 'restart' } else { 'start' } }) -join ', '
        $right = if ($BackToRuns) { 'start, restart, restart' } else { 'start, restart, start' }
        if ($shown.Count -lt 2 -or -not $right.StartsWith($texts)) {
            Write-Host "FAIL: the startup film had its text as in: $texts"; $failures++
        }
    } elseif (-not $missing.Count -and $bar -ge 13) {
        Write-Host "ok: ${name}: the cover showed, and the boot screen's bar went on from it at $bar%"
    } else {
        Write-Host "FAIL: ${name}: the bar began at $bar%, lines missing: $($missing -join '; ')"; $failures++
    }
}

if (-not $onWindows -and -not $film) {
    if ($coverSeen -and $coversLeft -eq 0) {
        Write-Host 'ok: the cover''s process was there, and gone once the boot screen had closed it'
    } else {
        Write-Host "FAIL: the cover's process: seen while it showed: $coverSeen, left once it was closed: '$coversLeft'"; $failures++
    }
}

# what was changed last is saved, on both ways out.
$saved = Get-Content -LiteralPath (Join-Path $data 'settings.ini') -Raw
foreach ($name in 'feature_auto_restart', 'feature_pb_ghost') {
    if ($saved -match "(?m)^$name = on\r?$") {
        Write-Host "ok: $name, changed right before the game ended, is saved"
    } else {
        Write-Host "FAIL: $name, changed right before the game ended, isn't in settings.ini"; $failures++
    }
}

# every game that ended stopped the client to the end: one that crashed there has no such line.
$ended = if ($BackToRuns) { 2 } else { 3 }
$stopped = @(
    'p2sr.previous.log', 'p2sr.log' | ForEach-Object { Join-Path $logs $_ } |
        Where-Object { Test-Path -LiteralPath $_ } | ForEach-Object { Get-Content -LiteralPath $_ } |
        Where-Object { $_ -match 'client stopped: everything is saved' }
).Count
if ($stopped -ge $ended) {
    Write-Host "ok: the client stopped to the end in $stopped games"
} else {
    Write-Host "FAIL: the client stopped to the end in $stopped of $ended games"; $failures++
}

# the first game's end (Windows, where p2sr.exe outlives it): from its engine's return to the new one
# going on, about 0.3 s. it took 6 s and more while closing the loaded pages was slow.
if ($onWindows) {
    $swap = @(
        'p2sr.previous.log', 'p2sr.log' | ForEach-Object { Join-Path $logs $_ } |
            Where-Object { Test-Path -LiteralPath $_ } | ForEach-Object { Get-Content -LiteralPath $_ } |
            Where-Object { $_ -match 'the game exited with|restart: back from a restart' } | Select-Object -First 2 |
            ForEach-Object { [TimeSpan]::Parse(($_ -split ' ')[0], [Globalization.CultureInfo]::InvariantCulture) }
    )
    $gap = if ($swap.Count -eq 2) { ($swap[1] - $swap[0]).TotalSeconds } else { -1 }
    if ($gap -lt 0 -and $swap.Count -eq 2) { $gap += 86400 } # past midnight
    if ($gap -ge 0 -and $gap -lt 3) {
        Write-Host ('ok: the first game was gone {0:0.00} s after its engine ended' -f $gap)
    } else {
        Write-Host ('FAIL: the first game was gone {0:0.00} s after its engine ended (builds or games beside this test slow it down)' -f $gap)
        $failures++
    }
}

# how long a restart took.
$withTime = if ($seen.Count -eq $marks.Count) { ($seen[$marks[3]] - $seen[$marks[1]]).TotalSeconds } else { -1 }
Write-Host ('restart with instant savestates: {0:0.0} s from the click to the map' -f $withTime)

# the restart's stages, from the logs' own times.
foreach ($name in 'p2sr.previous.log', 'p2sr.log') {
    $path = Join-Path $logs $name
    if (Test-Path -LiteralPath $path) {
        Get-Content -LiteralPath $path |
            Where-Object {
                $_ -match '\[p2sr\] (restart: |p2sr\.exe .* starting|starting the game|the game exited|boot: the boot screen showed|load \d+ )'
            } |
            ForEach-Object { Write-Host "  $name $_" }
    }
}

if ($KeepData) {
    Write-Host "user data kept in $data"
} else {
    Remove-Item -LiteralPath $data -Recurse -Force -ErrorAction Continue
}

if ($failures) { Write-Host "FAIL ($failures)"; exit 1 }
Write-Host 'PASS'
exit 0

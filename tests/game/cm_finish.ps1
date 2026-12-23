#!/usr/bin/env pwsh
# A finished challenge mode attempt never reaches the boards from a test run
# and is saved only when it's legal; the game pauses behind the
# run-finished panel, the attempt's demo stops at the finish and Watch demo
# plays it from the menu, its playback bar staying through a rewind.
# Runs tests/game/cm_finish.cfg and cm_finish_watch.cfg
# through scripts/game_test.ps1 with their own throwaway user data, then checks
# the run's console.log and that the player's own run history didn't change.
# Exit code 0 when every check passed.
#
#   pwsh tests/game/cm_finish.ps1
param(
    [string]$Build = '',
    [string]$Game = ''
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
. (Join-Path $repo 'scripts/lib/test_settings.ps1')

# the player's own run history, which a test must never write: its files
# before and after the run.
$appData = if ($env:APPDATA) {
    $env:APPDATA
} elseif ($env:XDG_DATA_HOME) {
    $env:XDG_DATA_HOME
} else {
    Join-Path $HOME '.local/share'
}
$realStore = Join-Path $appData 'P2SR Client'
function Get-StoreHash {
    if (-not (Test-Path -LiteralPath $realStore)) { return '' }
    $files = Get-ChildItem -LiteralPath $realStore -File -Filter 'history.db*' |
        Where-Object { $_.Name -ne 'history.db-shm' } |
        Sort-Object Name
    (
        $files | ForEach-Object { $_.Name + ':' + (Get-FileHash -LiteralPath $_.FullName -Algorithm SHA256).Hash }
    ) -join ';'
}
$storeBefore = Get-StoreHash

# two game runs, each short: the finishes and the panel's Restart, Next and
# Main menu (cm_finish.cfg), then Watch demo (cm_finish_watch.cfg). their
# console logs are checked together. the client's detail lines are on from the
# settings: a held row lets go when a level ends.
$lines = @()
$folders = @()
foreach ($script in 'cm_finish.cfg', 'cm_finish_watch.cfg') {
    $data = Join-Path ([IO.Path]::GetTempPath()) ('p2sr-test-data-' + [guid]::NewGuid().ToString('N'))
    Write-TestSettings $data 'console_details = 1'
    $folders += $data

    $arguments = @{ Script = (Join-Path $PSScriptRoot $script); DataFolder = $data; TimeoutSeconds = 420 }
    if ($Build) { $arguments.Build = $Build }
    if ($Game) { $arguments.Game = $Game }
    $output = & (Join-Path $repo 'scripts/game_test.ps1') @arguments 6>&1 | ForEach-Object { "$_" }
    $output | ForEach-Object { Write-Host $_ }
    if ($LASTEXITCODE -ne 0) {
        Write-Host "FAIL: the game test itself failed ($script, user data kept in $data)"
        exit 1
    }

    $console = Join-Path $data 'logs/console.log'
    if (-not (Test-Path -LiteralPath $console)) {
        Write-Host "FAIL: no console.log at $console"
        exit 1
    }
    $lines += Get-Content -LiteralPath $console -Encoding UTF8
    if ($script -eq 'cm_finish.cfg') { $chambers = $lines }
}

$failed = $false
function Test-Check([string]$name, [bool]$ok, [string]$detail) {
    if ($ok) { Write-Host "ok: $name" } else { Write-Host "FAIL: $name ($detail)"; $script:failed = $true }
}

$uploads = @($lines | Where-Object { $_ -match 'PlayerLocal::UpdateLeaderboardData for' })
Test-Check 'the game never uploaded a finish' ($uploads.Count -eq 0) "$($uploads.Count) upload lines"
$guarded = @(
    $lines |
        Where-Object {
            $_ -match 'leaderboard guard: kept the finish from the boards \(test runs never go to the boards\)'
        }
)
Test-Check 'the guard kept every finish from the boards' ($guarded.Count -ge 3) "$($guarded.Count) kept"
$through = @($lines | Where-Object { $_ -match 'leaderboard guard: the game uploads the finish' })
Test-Check 'the guard let nothing through' ($through.Count -eq 0) "$($through.Count) let through"
$popups = @($lines | Where-Object { $_ -match 'hide_cm_popup: kept the stock popup closed \(leaderboard_open 1\)' })
Test-Check 'the stock scoreboard stayed closed' ($popups.Count -ge 3) "$($popups.Count) kept closed"

$finished = @($lines | Where-Object { $_ -match 'run finished: ' -and $_ -notmatch 'watch demo plays' })
Test-Check 'the panel opened for every finish' ($finished.Count -ge 3) "$($finished.Count) finishes"
if ($finished.Count -ge 3) {
    Test-Check 'every finish is saved, performance fixes on' (
        @($finished | Where-Object { $_ -match ', Saved;' }).Count -eq $finished.Count
    ) (
        $finished -join ' | '
    )
    Test-Check 'no finish went to the boards' (
        @($finished | Where-Object { $_ -match 'A test run: not submitted to the boards' }).Count -eq $finished.Count
    ) (
        $finished -join ' | '
    )
}

# the panel's Restart, Next chamber and Main menu took clicks; the next
# chamber had the game's own session; the menu was up after Main menu.
$clicked = @($lines | Where-Object { $_ -match 'ui probe +clicked select\([012]\)' })
Test-Check 'Restart, Next chamber and Main menu took clicks' (
    $clicked.Count -ge 3
) "$($clicked.Count) clicks"
# a demo plays without a session, so only the chambers' own run counts.
$sessionless = @($chambers | Where-Object { $_ -match 'NO GAME SESSION' })
Test-Check 'every chamber had the game''s challenge mode session' (
    $sessionless.Count -eq 0
) "$($sessionless.Count) loads without one"
$menu = @($chambers | Where-Object { $_ -match 'ui probe +shown: main_menu' })
Test-Check 'Main menu left for the menu' ($menu.Count -ge 1) 'the main menu wasn''t open'

# the game paused behind the panel the stock way, and ran again after Restart.
$pauseLines = @(
    $lines | Where-Object { $_ -match 'pause menu: (open|closed), game (paused|running), game ui (up|down)' }
)
$pausedBehind = @($pauseLines | Where-Object { $_ -match 'pause menu: closed, game paused, game ui up' })
Test-Check 'the game paused behind the panel after every finish' ($pausedBehind.Count -ge 3) ($pauseLines -join ' | ')
$running = @($pauseLines | Where-Object { $_ -match 'pause menu: closed, game running' })
Test-Check 'the game ran again after Restart' ($running.Count -ge 1) ($pauseLines -join ' | ')

# each finished attempt's demo stopped at the finish: the engine's "Completed
# demo" comes before the panel's line, not after it.
$stoppedAtFinish = $true
$lastRecording = ''
foreach ($line in $lines) {
    if ($line -match '^Recording to ') { $lastRecording = 'recording' }
    elseif ($line -match '^Completed demo') { $lastRecording = 'completed' }
    elseif ($line -match 'run finished: [^w]' -and $lastRecording -ne 'completed') { $stoppedAtFinish = $false }
}
Test-Check 'every finished attempt''s demo stopped at the finish' $stoppedAtFinish 'a demo was still recording when the panel opened'

# Watch demo played the finished attempt's own file, complete and in the demos folder.
$watch = $lines |
    ForEach-Object { [regex]::Match($_, 'run finished: watch demo plays: (.+)$') } |
    Where-Object Success |
    Select-Object -Last 1
$watchOk = $false
$watchDetail = 'no "watch demo plays" line'
if ($watch) {
    $demoPath = $watch.Groups[1].Value.Trim()
    $demoName = Split-Path -Leaf $demoPath
    $inFolder = (Split-Path -Leaf (Split-Path -Parent $demoPath)) -eq 'demos'
    $ticks = 0
    if (Test-Path -LiteralPath $demoPath) {
        # the header's playback ticks (after the magic, two ints, four
        # 260-byte strings and the playback time) are written when it stops.
        $bytes = [IO.File]::ReadAllBytes($demoPath)
        if ($bytes.Length -gt 1064) { $ticks = [BitConverter]::ToInt32($bytes, 1060) }
    }
    $played = @($lines | Where-Object { $_ -match '^Playing demo from ' -and $_.Contains($demoName) })
    $watchOk = $inFolder -and $ticks -gt 0 -and $played.Count -ge 1
    $watchDetail = "$demoPath, in demos: $inFolder, ticks: $ticks, playdemo lines: $($played.Count)"
}
Test-Check 'Watch demo played the finished attempt''s complete demo' $watchOk $watchDetail

# the playback controls through a rewind and back to the start: the
# bar and its seek bar stay, and the position goes back with the demo.
$states = @(
    $lines |
        ForEach-Object {
            [regex]::Match(
                $_, '\[p2sr\] playback: (showing|hidden), position (\d+) of (\d+) ticks, seek bar (shown|hidden)'
            )
        } |
        Where-Object Success
)
$statesDetail = ($states | ForEach-Object { $_.Value }) -join ' | '
$barKept = $states.Count -eq 5 -and
    @(
        $states |
            Where-Object {
                $_.Groups[1].Value -eq 'showing' -and $_.Groups[4].Value -eq 'shown' -and [int]$_.Groups[3].Value -gt 0
            }
    ).Count -eq 5
Test-Check 'the playback bar and its seek bar stayed through the rewind' $barKept $statesDetail
if ($states.Count -eq 5) {
    $before = [int]$states[0].Groups[2].Value
    $rewound = [int]$states[1].Groups[2].Value
    $started = [int]$states[3].Groups[2].Value
    $target = [Math]::Max(0, $before - 300)  # a short attempt's demo starts less than 5 s back
    Test-Check 'the position went back 5 s' (
        $rewound -lt $before -and $rewound -ge $target -and $rewound -le $target + 120
    ) $statesDetail
    Test-Check 'the position went back to the start' ($started -le 120) $statesDetail
}

$storeAfter = Get-StoreHash
Test-Check "the player's run history is unchanged" ($storeBefore -eq $storeAfter) 'history.db changed during the run'

if ($failed) {
    Write-Host "user data kept in $($folders -join ' and ')"
    exit 1
}

$folders | ForEach-Object { Remove-Item -LiteralPath $_ -Recurse -Force -ErrorAction Continue }
Write-Host 'PASS'
exit 0

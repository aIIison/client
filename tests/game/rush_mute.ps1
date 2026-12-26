#!/usr/bin/env pwsh
# The game is silent while the client rushes it, and is heard again afterwards: an instant restart's wait for the
# level's start, a takeover on the way to its point and one cancelled there, and a demo's skips. A host_timescale set
# by hand keeps its sound. Counts the channel paints the client silenced, from its detail lines.
# Exits 1 when a rush isn't silent, something else is, or the sound doesn't come back.
#
#   pwsh tests/game/rush_mute.ps1 -Demos <folder of board_<id>.dem>
# The network must reach the boards, for the WR the takeover plays. -Demos holds demos that then needn't be
# downloaded. On Linux the game needs its sound engine: run it with SDL's dummy audio driver and without -nosound
# (docs/re/dialogue_mute.md).
param(
    [string]$Map = 'sp_a2_laser_chaining',
    # one with an arrival elevator: the wait for its door is long enough to hurry.
    [string]$RestartMap = 'sp_a1_intro3',
    # two of the run's points, by their numbers in the takeover's list.
    [int]$Point = 5,
    [int]$OtherPoint = 4,
    [string]$Demos = '',
    # a file that gets the game's console lines.
    [string]$Out = '',
    [string]$Build = '',
    [string]$Game = ''
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
. (Join-Path $repo 'scripts/lib/test_settings.ps1')

# the first attempt shows when the player can go, by walking off. then the first restart keeps the level's start, and
# hurries to it.
$lines = @('p2sr_wait 30', 'developer 1', 'engine_no_focus_sleep 0', 'p2sr_mode practice', 'bind w')
$lines += "p2sr_practice_start $RestartMap cm", 'p2sr_wait_event level_start 180', 'p2sr_wait 60'
$lines += 'p2sr_test_key w down', 'p2sr_wait_seconds 6', 'p2sr_test_key w up'
$lines += 'echo PART restart', 'p2sr_restart', 'p2sr_wait_event level_start 180', 'p2sr_wait_seconds 5'

# the player's own speed, as fast as the client's.
$lines += 'echo PART speed', 'sv_cheats 1', 'host_timescale 10', 'p2sr_wait_seconds 3', 'host_timescale 1'
$lines += 'p2sr_wait_seconds 1'

$lines += "p2sr_practice_start $Map cm", 'p2sr_wait_event level_start 180', 'p2sr_wait_seconds 3'

# the pause menu fetches the WR's demo and reads its points.
$lines += 'gameui_activate', 'p2sr_wait_seconds 20', 'gameui_hide', 'p2sr_wait 30', "p2sr_takeover $Point"
$lines += 'echo PART takeover', 'p2sr_takeover', 'p2sr_wait_event level_start 60', 'p2sr_wait_seconds 20'

# another point, as the first one's lead-in is kept; leaving Practice on the way there cancels it.
$lines += "p2sr_takeover $OtherPoint", 'echo PART cancel', 'p2sr_takeover', 'p2sr_wait_event level_start 60'
$lines += 'p2sr_wait 8', 'p2sr_mode run', 'p2sr_wait_seconds 4'

# a short demo in place of the client's own, then ahead and back in it.
$lines += 'p2sr_mode practice', 'stop', 'p2sr_wait 30', 'record p2sr_rush_mute', 'p2sr_wait_seconds 25', 'stop'
$lines += 'p2sr_wait 30'
$lines += 'disconnect', 'p2sr_wait 60', 'echo PART demo', 'playdemo p2sr_rush_mute', 'p2sr_wait_seconds 12'
$lines += 'p2sr_expect_state demo_playback 1'
$lines += 'echo PART ahead', 'demo_gototick 1100', 'p2sr_wait_seconds 2'
$lines += 'echo PART back', 'demo_gototick 200', 'p2sr_wait_seconds 6', 'stopdemo', 'p2sr_wait_seconds 2'

# this line has the last count.
$lines += 'echo PART end', 'p2sr_feature dialogue_mute 1', 'p2sr_wait 5', 'p2sr_status', 'p2sr_pass'

$data = Join-Path ([IO.Path]::GetTempPath()) ('p2sr-test-data-' + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Force -Path (Join-Path $data 'demo_cache') | Out-Null
try {
    Write-TestSettings $data @('console_details = 1', 'instant_restart_lead = 1')
    $script = Join-Path $data 'rush_mute.cfg'
    Set-Content -LiteralPath $script -Value ($lines -join "`n") -Encoding ASCII
    if ($Demos) { Copy-Item -Path (Join-Path $Demos 'board_*.dem') -Destination (Join-Path $data 'demo_cache') }

    $arguments = @{ Mixer = $true; Script = $script; DataFolder = $data; InstantSavestates = $true }
    if ($Build) { $arguments.Build = $Build }
    if ($Game) { $arguments.Game = $Game }
    & (Join-Path $repo 'scripts/game_test.ps1') @arguments 6>&1 |
        Where-Object { $_ -match 'test (PASS|FAIL)' } | ForEach-Object { Write-Host $_ }

    $log = @(Get-Content -LiteralPath (Join-Path $data 'logs/console.log') -Encoding UTF8)
    if ($Out) { Set-Content -LiteralPath $Out -Value $log -Encoding UTF8 }
} finally {
    Remove-Item -LiteralPath $data -Recurse -Force -ErrorAction Continue
}

# each part's rushes: how many channel paints had been silenced before one, and once its sound was back.
$failed = 0
$part = ''
$rushed = @()
$rushes = @{}
$last = 0
$muted = $false
foreach ($line in $log) {
    if ($line -match '^PART (\w+)') { $part = $Matches[1]; continue }
    if ($line -notmatch '\[p2sr\] (rush: the game is muted|rush: the sound is back|dialogue_mute on), (\d+) channel') {
        continue
    }

    $what = $Matches[1]
    $silenced = [long]$Matches[2] - $last
    $last = [long]$Matches[2]

    # a rush may begin before the last one's sound is back. otherwise nothing is silenced.
    if ($muted) { $rushes[$part] += $silenced }
    elseif ($silenced) { Write-Host "FAIL: $silenced silenced before $part"; ++$failed }

    $muted = $what -eq 'rush: the game is muted'
    if ($muted) { $rushed += $part }
    if ($part -eq 'end') { $ended = $true }
}

# a skip ahead is over in one frame, in which nothing has to play.
foreach ($name in 'restart', 'takeover', 'cancel', 'ahead', 'back') {
    Write-Host "${name}: $([long]$rushes[$name]) channel paints silenced"
    if ($rushed -notcontains $name) { Write-Host "FAIL: ${name}: the game was not muted"; ++$failed }
    elseif (-not $rushes[$name] -and $name -ne 'ahead') { Write-Host "FAIL: ${name}: nothing silenced"; ++$failed }
}
if ($rushed -contains 'speed') { Write-Host "FAIL: muted at the player's own speed"; ++$failed }
if ($muted) { Write-Host 'FAIL: the sound is not back'; ++$failed }
if (-not $ended) { Write-Host 'FAIL: the script did not get to its end'; ++$failed }

if ($failed) { Write-Host "FAIL: $failed checks"; exit 1 }
Write-Host 'PASS'

#!/usr/bin/env pwsh
# Takeovers in single player: the WR's run of each chamber plays up to one of its points and hands the player over,
# then up to a point of the player's own, picked with the key, and up to that again after a restart. Prints how far
# the game was from the run at each handover. Then the player dies while the run plays, which has to end the takeover.
# Exits 1 when a handover is missing or further off than -Units, or the takeover goes on after the death.
#
#   pwsh tests/game/takeover.ps1
#   pwsh tests/game/takeover.ps1 -Maps sp_a2_trust_fling -Point 4 -Demos <folder of board_<id>.dem>
# The network must reach the boards. -Demos holds demos that then needn't be downloaded.
param(
    [string[]]$Maps = @('sp_a1_intro5', 'sp_a2_laser_chaining', 'sp_a2_sphere_peek', 'sp_a2_dual_lasers',
        'sp_a2_trust_fling'),
    # which of the run's points, by its number in the list; 0 is the moment the key is pressed.
    [int]$Point = 5,
    [double]$Units = 1.0,
    [string]$Demos = '',
    # a file that gets the game's console lines.
    [string]$Out = '',
    [string]$Build = '',
    [string]$Game = ''
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
. (Join-Path $repo 'scripts/lib/test_settings.ps1')
. (Join-Path $repo 'scripts/lib/frame_ticks.ps1')

# one game for a chamber, as the test mode ends a script after 300 seconds; returns its console lines.
function Read-Takeovers([string]$Map) {
    $lines = @('p2sr_wait 30', 'developer 1', 'engine_no_focus_sleep 0', 'p2sr_mode practice')
    $lines += "echo TAKEOVER $Map", "p2sr_practice_start $Map cm", 'p2sr_wait_event level_start 180'

    # the pause menu fetches the WR's demo and reads its points.
    $lines += 'p2sr_wait_seconds 5', 'gameui_activate', 'p2sr_wait_seconds 20', 'gameui_hide', 'p2sr_wait 30'

    # up to one of them.
    $lines += "p2sr_test_takeover $Point", 'echo HANDOVER point', 'p2sr_takeover', 'p2sr_wait_event level_start 60'
    $lines += 'p2sr_wait_seconds 15', 'getpos', 'p2sr_compare', 'p2sr_status'

    # the player's own moment, five seconds in.
    $lines += 'p2sr_test_takeover 0', 'echo HANDOVER own', 'restart_level', 'p2sr_wait_event level_start 60'
    $lines += $frameTicksLines + 'p2sr_debug_events 0'
    $lines += 'p2sr_wait_seconds 5', 'p2sr_takeover', 'p2sr_wait 10', 'getpos'

    # and the same again.
    $lines += 'echo HANDOVER again', 'p2sr_takeover', 'p2sr_wait_event level_start 60', 'p2sr_wait_seconds 8'
    $lines += 'getpos'

    # nothing of the player is saved while the run plays, and their death ends it.
    $lines += 'echo HANDOVER death', 'p2sr_takeover', 'p2sr_wait_event level_start 60', 'p2sr_wait_seconds 1'
    $lines += 'p2sr_mark 1', 'kill', 'p2sr_wait_event level_start 60', 'p2sr_wait_seconds 8', 'p2sr_status'
    $lines += 'p2sr_mode run', 'p2sr_wait 10', 'p2sr_status', 'p2sr_pass'

    $data = Join-Path ([IO.Path]::GetTempPath()) ('p2sr-test-data-' + [guid]::NewGuid().ToString('N'))
    New-Item -ItemType Directory -Force -Path (Join-Path $data 'cache/demos') | Out-Null
    try {
        # the handover is a detail line.
        Write-TestSettings $data @('console_details = 1')

        $script = Join-Path $data 'takeover.cfg'
        Set-Content -LiteralPath $script -Value ($lines -join "`n") -Encoding ASCII
        if ($Demos) { Copy-Item -Path (Join-Path $Demos 'board_*.dem') -Destination (Join-Path $data 'cache/demos') }

        $arguments = @{ Script = $script; DataFolder = $data }
        if ($Build) { $arguments.Build = $Build }
        if ($Game) { $arguments.Game = $Game }
        & (Join-Path $repo 'scripts/game_test.ps1') @arguments 6>&1 | Out-Null

        $console = Join-Path $data 'logs/console.log'
        if ($Out) { Get-Content -LiteralPath $console -Encoding UTF8 | Add-Content -LiteralPath $Out -Encoding UTF8 }
        Get-Content -LiteralPath $console -Encoding UTF8
    } finally {
        Remove-Item -LiteralPath $data -Recurse -Force -ErrorAction Continue
    }
}

$log = foreach ($map in $Maps) { Read-Takeovers $map }

# the handover each part ended with.
$handovers = @{}
$deaths = @{}
$refusals = @{}
$map = ''
$part = ''
foreach ($line in $log) {
    if ($line -match '^TAKEOVER (\w+)') { $map = $Matches[1]; $part = '' }
    elseif ($line -match '^HANDOVER (\w+)') { $part = $Matches[1] }
    elseif ($part -and $line -match 'takeover: yours at run tick (\d+) \((.+), \d+ into the run\), our game ([\d.]+)') {
        $handovers["$map $part"] = @{ Tick = [int]$Matches[1]; Name = $Matches[2]; Off = [double]$Matches[3] }
    }
    elseif ($line -match 'takeover: You died') { $deaths[$map] = $true }
    elseif ($line -match 'bookmarks: wait until') { $refusals[$map] = $true }
}

# a key pressed at the same moment counts in that frame.
$frame = Get-FrameTicks $log
Write-Host "a frame here runs up to $frame ticks"

# our game goes its own way for one frame before the player is put on the run: twice as long, twice as far.
$near = $Units * [math]::Max(1, $frame / 2)

$failed = 0
foreach ($map in $Maps) {
    foreach ($part in 'point', 'own', 'again') {
        $handover = $handovers["$map $part"]
        if (-not $handover) { Write-Host "$map ${part}: no handover"; ++$failed; continue }

        # the second time at the player's own point is the same moment.
        $apart = [math]::Abs($handover.Tick - $handovers["$map own"].Tick)
        $moved = $part -eq 'again' -and $apart -gt $frame
        if ($handover.Off -gt $near -or $moved) { ++$failed }
        Write-Host "$map ${part}: tick $($handover.Tick) ($($handover.Name)), $($handover.Off) units off"
    }

    # the player died before the point, so there is no handover.
    $ended = $deaths[$map] -and -not $handovers["$map death"]
    if (-not $ended) { ++$failed }
    if (-not $refusals[$map]) { ++$failed }
    Write-Host "$map death: takeover ended $([bool]$ended), bookmark refused $([bool]$refusals[$map])"
}
if ($failed) { Write-Host "FAIL: $failed checks"; exit 1 }
Write-Host 'PASS'

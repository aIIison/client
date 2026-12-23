#!/usr/bin/env pwsh
# A takeover in Solo Co-op: the WR's run of a coop chamber plays up to a point for the robot beside a recorded partner
# (-Partner is that partner's robot), or for both robots with -Partner none, where -Player is the player's own. Then
# -Retries times from the lead-in, by the Take over key and the Restart key in turn, and once from the chamber's start.
# Checks in console.log that every handover is on the run, a tick apart at most, that the partner is on the same tick
# and places its next portals when its run did, and that the keyboard is the player's own robot's again after a switch.
# Exits 1 when a check fails.
#
#   pwsh tests/game/takeover_coop.ps1
#   pwsh tests/game/takeover_coop.ps1 -Maps mp_coop_fling_3 -Partner blue
#   pwsh tests/game/takeover_coop.ps1 -Maps mp_coop_doors -Partner none -Player orange
# The network must reach the boards.
param(
    [string[]]$Maps = @('mp_coop_doors', 'mp_coop_fling_3'),
    [ValidateSet('orange', 'blue', 'none')][string[]]$Partner = @('orange', 'blue'),
    [ValidateSet('orange', 'blue')][string]$Player = 'blue',
    # one of the run's points, by its number in the list.
    [int]$Point = 2,
    [int]$Retries = 10,
    # a file that gets the game's console lines.
    [string]$Out = '',
    [string]$Build = '',
    [string]$Game = ''
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
. (Join-Path $repo 'scripts/lib/test_settings.ps1')

$failed = $false
function Test-Check([string]$Name, [bool]$Passed, [string]$Detail) {
    if ($Passed) { Write-Host "ok: $Name" } else { Write-Host "FAIL: $Name ($Detail)"; $script:failed = $true }
}

function Get-Script([string]$Map, [string]$With) {
    $lines = @('p2sr_wait 30', 'engine_no_focus_sleep 0', 'p2sr_mode practice', 'p2sr_compare wr')
    $lines += if ($With -eq 'none') { "p2sr_practice_start $Map cm" } else { "p2sr_practice_partner $Map" }
    $lines += 'p2sr_wait_event level_start 180', 'p2sr_debug_events 1', 'p2sr_wait_seconds 5'
    if ($With -eq 'none' -and $Player -eq 'orange') { $lines += 'p2sr_switch_robot', 'p2sr_wait 30' }

    # the pause menu fetches the run's demos and reads its points.
    $lines += 'gameui_activate', 'p2sr_wait_seconds 20', 'gameui_hide', 'p2sr_wait 30', 'p2sr_takeover points'

    # the first one plays from the chamber's start.
    $lines += "p2sr_takeover $Point", 'echo FIRST', 'p2sr_takeover', 'p2sr_wait_event level_start 60'
    $lines += 'p2sr_wait_seconds 20', 'p2sr_status'

    # each retry starts with the other robot at the controls, and W held; neither is there after it. while the run
    # plays there is no switching.
    for ($retry = 1; $retry -le $Retries; ++$retry) {
        $key = if ($retry % 2) { 'p2sr_takeover' } else { 'p2sr_restart' }
        $lines += "echo RETRY $retry", 'p2sr_switch_robot', 'p2sr_wait 5', 'p2sr_test_key w down', 'p2sr_wait 5'
        $lines += $key, 'p2sr_wait 8', 'p2sr_switch_robot', 'p2sr_wait_seconds 3', 'in_forceuser'
        $lines += 'p2sr_test_key w up'
    }

    $lines += 'echo FULL', 'p2sr_restart full', 'p2sr_wait_event level_start 60', 'p2sr_wait_seconds 20'
    $lines += 'p2sr_status', 'echo DONE', 'p2sr_takeover points', 'p2sr_pass'
    return $lines
}

# what the log has between an echoed marker and the next one.
function Read-Attempt([string[]]$Log, [string]$Marker) {
    $attempt = @{
        Handover = ''; Tick = 0; Off = 0.0; Partner = 0.0; Portals = @(); Loads = 0; Refused = 0; Robot = ''
    }
    $inside = $false
    foreach ($line in $Log) {
        if ($line -match '^(FIRST|RETRY|FULL|DONE)\b') { $inside = $line.Trim() -eq $Marker }
        elseif (-not $inside) { continue }
        elseif ($line -match 'event map_loaded') { ++$attempt.Loads }
        elseif ($line -match 'wait until the takeover gives you the controls') { ++$attempt.Refused }
        elseif ($line -match 'goes by its own timing from track tick ([\d.]+)') { $attempt.Partner = [double]$Matches[1] }
        elseif ($line -match 'recorded_partner: its portal of (.* happened in our game at run tick \d+)') {
            if ($attempt.Handover) { $attempt.Portals += $Matches[1] }
        }
        elseif ($line -match '"in_forceuser" = "(\d)"') { $attempt.Robot = $Matches[1] }
        elseif ($line -match 'takeover: yours at run tick (\d+) .*our game ([\d.]+) units off, (at [-\d. ]+)$') {
            $attempt.Tick = [int]$Matches[1]
            $attempt.Off = [double]$Matches[2]
            $attempt.Handover = "run tick $($Matches[1]) $($Matches[3])"
        }
    }

    return $attempt
}

function Test-Run([string]$Map, [string]$With) {
    $name = "$Map, partner $With"
    $data = Join-Path ([IO.Path]::GetTempPath()) ('p2sr-test-data-' + [guid]::NewGuid().ToString('N'))
    New-Item -ItemType Directory -Force -Path $data | Out-Null
    try {
        # the handover is a detail line.
        $settings = @('console_details = 1', 'takeover_lead_in = 0.5')
        if ($With -ne 'none') { $settings += "recorded_partner_robot = `"$With`"" }
        Write-TestSettings $data $settings

        $script = Join-Path $data 'takeover_coop.cfg'
        Set-Content -LiteralPath $script -Value ((Get-Script $Map $With) -join "`n") -Encoding ASCII

        $arguments = @{ Script = $script; DataFolder = $data; TimeoutSeconds = 600; InstantSavestates = $true }
        if ($Build) { $arguments.Build = $Build }
        if ($Game) { $arguments.Game = $Game }
        & (Join-Path $repo 'scripts/game_test.ps1') @arguments 6>&1 | Select-Object -Last 2 |
            ForEach-Object { Write-Host "$_" }
        Test-Check "$name`: the game run" ($LASTEXITCODE -eq 0) "exit code $LASTEXITCODE"

        $log = @(Get-Content -LiteralPath (Join-Path $data 'logs/console.log') -Encoding UTF8)
        if ($Out) { $log | Add-Content -LiteralPath $Out -Encoding UTF8 }
    } finally {
        Remove-Item -LiteralPath $data -Recurse -Force -ErrorAction Continue
    }

    $first = Read-Attempt $log 'FIRST'
    $full = Read-Attempt $log 'FULL'
    $retried = @(1..$Retries | ForEach-Object { Read-Attempt $log "RETRY $_" })
    $all = @($first) + $retried + @($full)

    $places = @($all | ForEach-Object { $_.Handover } | Group-Object)
    $places | ForEach-Object { Write-Host "  $($_.Count) times: $($_.Name)" }
    # a frame runs one tick or two, so a handover can be a tick early.
    $ticks = $all | ForEach-Object { $_.Tick } | Measure-Object -Minimum -Maximum
    Test-Check "$name`: every handover on the run's tick" (
        $ticks.Minimum -gt 0 -and $ticks.Maximum - $ticks.Minimum -le 1
    ) "$($ticks.Minimum) to $($ticks.Maximum)"

    # less than a tick of running; a guest's demo tells its places less exactly than a host's.
    $far = @($all | Where-Object { $_.Off -gt 3 })
    Test-Check "$name`: our game was on the run by itself" ($far.Count -eq 0) "$($far.Off) units off"

    $loads = @($retried | Where-Object { $_.Loads -ne 0 }).Count
    Test-Check "$name`: a retry loads nothing" ($loads -eq 0) "$loads do"

    # the handover lies one frame before the partner's next step.
    if ($With -ne 'none') {
        $apart = @($all | Where-Object { [Math]::Abs($_.Partner - $_.Tick) -gt 2 })
        Test-Check "$name`: the partner goes on from the same tick" (
            $apart.Count -eq 0
        ) "$($apart.Partner), not $($apart.Tick)"
    }

    # its portals after it, as far as the player who only stands there lets it go on.
    if ($With -ne 'none') {
        $portals = $first.Portals -join "`n"
        Write-Host "  the partner's portals after the first: $($first.Portals -join '; ')"
        $elsewhere = @($all | Where-Object {
                $placed = $_.Portals -join "`n"
                -not ($portals.StartsWith($placed) -or $placed.StartsWith($portals))
            })
        Test-Check "$name`: the partner's portals come the same each time" (
            $elsewhere.Count -eq 0
        ) "$($elsewhere.Count) times not"
    }

    $own = if ($With -eq 'blue' -or ($With -eq 'none' -and $Player -eq 'orange')) { '1' } else { '0' }
    $other = @($retried | Where-Object { $_.Robot -ne $own }).Count
    Test-Check "$name`: the player has their own robot after a retry" ($other -eq 0) "$other times not"

    $switched = @($retried | Where-Object { $_.Refused -ne 1 }).Count
    Test-Check "$name`: no switch while the run plays" ($switched -eq 0) "$switched times"
}

foreach ($map in $Maps) {
    foreach ($with in $Partner) { Test-Run $map $with }
}

if ($failed) { Write-Host 'FAIL'; exit 1 }
Write-Host 'PASS'

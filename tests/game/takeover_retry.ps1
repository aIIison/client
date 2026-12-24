#!/usr/bin/env pwsh
# A takeover's retries in a game with instant savestates: the WR's run of a chamber plays up to a point, and then
# -Retries times from the savestate of its lead-in, with W held all along, by the Take over key and the Restart key in
# turn. Checks in console.log that every retry hands over on the same tick and place without a load, a frame of this
# machine apart at most, and that another point makes a savestate of its own. With -NoMemory none can be made: one notice, and every retry loads the chamber.
# Exits 1 when a check fails.
#
#   pwsh tests/game/takeover_retry.ps1
#   pwsh tests/game/takeover_retry.ps1 -Retries 3 -NoMemory
# The network must reach the boards. -Demos holds demos that then needn't be downloaded.
param(
    [string]$Map = 'sp_a1_intro5',
    # two of the run's points, by their numbers in the list.
    [int]$Point = 5,
    [int]$OtherPoint = 3,
    [int]$Retries = 50,
    [switch]$NoMemory,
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

$lines = @('p2sr_wait 30', 'engine_no_focus_sleep 0', 'p2sr_mode practice')
if ($NoMemory) { $lines += 'p2sr_test_no_memory' }
$lines += "p2sr_practice_start $Map cm", 'p2sr_wait_event level_start 180'
$lines += $FrameTicksLines + 'p2sr_debug_events 1'

# the pause menu fetches the WR's demo and reads its points.
$lines += 'p2sr_wait_seconds 5', 'gameui_activate', 'p2sr_wait_seconds 20', 'gameui_hide', 'p2sr_wait 30'

# the first one plays from the chamber's start.
$lines += "p2sr_takeover $Point", 'p2sr_takeover', 'p2sr_wait_event level_start 60', 'p2sr_wait_seconds 12'

# a retry from memory gives the controls at once, with no lead-in. W isn't held for long after a handover: where the
# player walks into something deadly, the chamber would load for that.
$wait = if ($NoMemory) { 'p2sr_wait_event level_start 60', 'p2sr_wait_seconds 5' } else { 'p2sr_wait_seconds 2' }
$lines += 'p2sr_test_key w down'
for ($retry = 1; $retry -le $Retries; ++$retry) {
    $key = if ($retry % 2) { 'p2sr_takeover' } else { 'p2sr_restart' }
    $lines += @("echo RETRY $retry", $key) + $wait
}
$lines += 'p2sr_test_key w up'

# another point: the chamber loads once more, and its own lead-in is kept.
$lines += "p2sr_takeover $OtherPoint", 'echo OTHER first', 'p2sr_takeover', 'p2sr_wait_event level_start 60'
$lines += @('p2sr_wait_seconds 12', 'echo OTHER again', 'p2sr_takeover') + $wait
$lines += 'echo DONE', 'p2sr_status', 'p2sr_pass'

$failed = $false
function Test-Check([string]$Name, [bool]$Passed, [string]$Detail) {
    if ($Passed) { Write-Host "ok: $Name" } else { Write-Host "FAIL: $Name ($Detail)"; $script:failed = $true }
}

# what the log has between an echoed marker and the next one: its handover, and whether the chamber loaded.
function Read-Attempt([string[]]$Log, [string]$Marker) {
    $attempt = @{ Handover = ''; Loads = 0 }
    $inside = $false
    foreach ($line in $Log) {
        if ($line -match '^(RETRY|OTHER|DONE)\b') { $inside = $line.Trim() -eq $Marker }
        elseif (-not $inside) { continue }
        elseif ($line -match 'event map_loaded') { ++$attempt.Loads }
        elseif ($line -match 'takeover: yours at (run tick \d+) .*, (at [-\d. ]+)$') {
            $attempt.Handover = "$($Matches[1]) $($Matches[2])"
        }
    }

    return $attempt
}

$data = Join-Path ([IO.Path]::GetTempPath()) ('p2sr-test-data-' + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Force -Path (Join-Path $data 'demo_cache') | Out-Null
try {
    # the handover is a detail line.
    Write-TestSettings $data @('console_details = 1', 'takeover_lead_in = 0')

    $script = Join-Path $data 'takeover_retry.cfg'
    Set-Content -LiteralPath $script -Value ($lines -join "`n") -Encoding ASCII
    if ($Demos) { Copy-Item -Path (Join-Path $Demos 'board_*.dem') -Destination (Join-Path $data 'demo_cache') }

    $arguments = @{ Script = $script; DataFolder = $data; TimeoutSeconds = 600; InstantSavestates = $true }
    if ($Build) { $arguments.Build = $Build }
    if ($Game) { $arguments.Game = $Game }
    & (Join-Path $repo 'scripts/game_test.ps1') @arguments 6>&1 | Select-Object -Last 3 | ForEach-Object { Write-Host "$_" }
    Test-Check 'the game run' ($LASTEXITCODE -eq 0) "exit code $LASTEXITCODE"

    $log = @(Get-Content -LiteralPath (Join-Path $data 'logs/console.log') -Encoding UTF8)
    if ($Out) { $log | Add-Content -LiteralPath $Out -Encoding UTF8 }
} finally {
    Remove-Item -LiteralPath $data -Recurse -Force -ErrorAction Continue
}

# the first tick and the last of some handovers are no more than one frame of this machine apart, and those on one tick
# are at one place.
function Test-OneMoment([string[]]$Handovers) {
    $places = @($Handovers | Select-Object -Unique)
    $ticks = @($places | ForEach-Object { if ($_ -match '^run tick (\d+) ') { [int]$Matches[1] } })
    if ($places.Count -eq 0 -or $ticks.Count -ne $places.Count) { return $false }

    $range = $ticks | Measure-Object -Minimum -Maximum
    $one_place = @($ticks | Select-Object -Unique).Count -eq $ticks.Count
    return $one_place -and $range.Maximum - $range.Minimum -lt $frame
}

$frame = Get-FrameTicks $log
Write-Host "  a frame here runs up to $frame ticks"

# every retry, against the first.
$loads = if ($NoMemory) { 1 } else { 0 }
$attempts = @(1..$Retries | ForEach-Object { Read-Attempt $log "RETRY $_" })
$places = @($attempts | ForEach-Object { $_.Handover } | Group-Object)
$places | ForEach-Object { Write-Host "  $($_.Count) times: $($_.Name)" }
Test-Check "$Retries retries hand over on one tick and place" (
    Test-OneMoment ($attempts | ForEach-Object { $_.Handover })
) "$($places.Count) of them"

$other = @($attempts | Where-Object { $_.Loads -ne $loads }).Count
Test-Check "each loads the chamber $loads times" ($other -eq 0) "$other don't"

# the other point.
$first = Read-Attempt $log 'OTHER first'
$again = Read-Attempt $log 'OTHER again'
Test-Check 'another point is played to, and its retry is the same' (
    (Test-OneMoment $first.Handover, $again.Handover) -and -not (Test-OneMoment $first.Handover, $attempts[0].Handover)
) "$($first.Handover), then $($again.Handover)"
Test-Check 'it loads the chamber for a savestate of its own' (
    $first.Loads -eq 1 -and $again.Loads -eq $loads
) "$($first.Loads), then $($again.Loads) loads"

$kept = @($log | Where-Object { $_ -match 'takeover: the lead-in was kept' })
$notices = @($log | Where-Object { $_ -match 'Retries play the run again here' })
if ($NoMemory) {
    Test-Check 'one notice, no savestate' ($notices.Count -eq 1 -and $kept.Count -eq 0) "$($notices.Count) notices"
} else {
    Test-Check 'two savestates, no notice' ($notices.Count -eq 0 -and $kept.Count -eq 2) "$($kept.Count) savestates"

    # the frame the savestate is asked for in, and the next one, which ends on the point.
    $early = @($log | ForEach-Object { if ($_ -match 'a retry starts (\d+) ticks before') { [int]$Matches[1] } })
    $late = @($early | Where-Object { $_ -gt $frame + 1 })
    Test-Check 'a retry starts at the point' ($early.Count -eq 2 -and $late.Count -eq 0) "$early ticks before"
    Write-Host "  a retry starts $early ticks before the point"

    $times = $log | ForEach-Object { if ($_ -match 'the lead-in loaded in (\d+) ms') { [int]$Matches[1] } } |
        Measure-Object -Minimum -Maximum -Average
    Write-Host ("  a load: {0} to {1} ms, {2:0} on average" -f $times.Minimum, $times.Maximum, $times.Average)
    $kept | ForEach-Object { Write-Host "  $_" }
}

if ($failed) { Write-Host 'FAIL'; exit 1 }
Write-Host 'PASS'

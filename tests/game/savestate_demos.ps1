#!/usr/bin/env pwsh
# Demos around a savestate load: a savestate taken while a demo records is loaded after that demo
# was finished, after a restart and after a death, with auto demos and with the player's own
# `record`. Checks that every finished attempt, also the one after a normal restart, has a demo of
# its own that is whole (signed, and as long as its header says), that no recording is left without
# an end, and that the player's own demo stays as they stopped it, with no other file beside it: the
# savestate taken while it recorded is gone, and one from before it leaves it alone. Exit code 0 on PASS.
#
#   pwsh tests/game/savestate_demos.ps1
param(
    [string]$Build = '',
    [string]$Game = '',
    [switch]$KeepData
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
. (Join-Path $repo 'scripts/lib/test_settings.ps1')

if (-not $Build) {
    $Build = Join-Path $repo $(if ($IsLinux) { 'build/linux-x86' } else { 'build/vs2022-x86/Release' })
}

$name = 'p2sr-savestate-demos-' + [guid]::NewGuid().ToString('N')
$script = Join-Path ([IO.Path]::GetTempPath()) "$name.cfg"
$data = Join-Path ([IO.Path]::GetTempPath()) $name

$finish = 'p2sr_test_teleport -1344 3760 -96', 'p2sr_wait_event cm_timer_stop 120', 'p2sr_wait_seconds 1'
$load = 'p2sr_savestate load 1', 'p2sr_wait_seconds 2'
$started = 'p2sr_wait_event cm_timer_start 120', 'p2sr_wait_seconds 2'

# the first attempt: a savestate 2 s in, and its finish.
$lines = @('p2sr_wait 30', 'p2sr_mode practice', 'p2sr_debug_events 1', 'p2sr_challenge_mode sp_a1_intro3')
$lines += $started + 'p2sr_savestate save 1' + 'p2sr_wait_seconds 1' + 'echo FINISH 1' + $finish

# loaded after a finish, after a restart, after a death: each time finished again.
$lines += $load + 'echo FINISH 2' + $finish
$lines += $load + 'p2sr_restart' + $started + $load + 'echo FINISH 3' + $finish
$lines += $load + 'kill' + 'p2sr_wait_seconds 6' + $load + 'echo FINISH 4' + $finish

# an attempt after a normal restart.
$lines += 'p2sr_restart full', $started, 'echo FINISH 5', $finish | ForEach-Object { $_ }

# the player's own recording, with a savestate from before it and one from inside it.
$lines += 'p2sr_feature auto_demos 0', 'p2sr_restart full', $started, 'p2sr_savestate save 3' | ForEach-Object { $_ }
$lines += 'p2sr_wait_seconds 1', 'record own', 'p2sr_wait_seconds 2', 'p2sr_savestate save 2', 'p2sr_wait_seconds 2'
$lines += 'echo STOP own', 'stop', 'p2sr_wait 10', 'echo LOAD own'
$lines += 'p2sr_savestate load 2', 'p2sr_wait_seconds 1', 'p2sr_savestate load 3', 'p2sr_wait_seconds 2'

# the recorder is free again: an attempt with a demo as always.
$lines += 'p2sr_feature auto_demos 1', 'p2sr_restart full', $started, 'echo FINISH 6', $finish | ForEach-Object { $_ }
$lines += 'p2sr_pass'

Set-Content -LiteralPath $script -Value ($lines -join "`n") -Encoding ASCII
Write-TestSettings $data @('feature_auto_demos = 1')

$arguments = @{ Script = $script; Build = $Build; DataFolder = $data; TimeoutSeconds = 420; InstantSavestates = $true }
if ($Game) { $arguments.Game = $Game }
& (Join-Path $repo 'scripts/game_test.ps1') @arguments
$ran = $LASTEXITCODE -eq 0
Remove-Item -LiteralPath $script -Force

$failed = $false
function Test-Check([string]$name, [bool]$ok, [string]$detail) {
    if ($ok) { Write-Host "ok: $name ($detail)" } else { Write-Host "FAIL: $name ($detail)"; $script:failed = $true }
}

Test-Check 'the game ran the script' $ran "exit code $LASTEXITCODE"
$log = @(Get-Content -LiteralPath (Join-Path $data 'logs/console.log') -Encoding UTF8)
$loads = @($log | Where-Object { $_ -match 'savestate \d loaded in' }).Count
Test-Check 'every load worked' ($loads -eq 6) "$loads of 6"

# the ticks a demo's header names, the tick of its last packet, and how many ticks one of its frames took. the
# header holds the magic, two ints, four 260-byte strings, the playback time, then the ticks and the frames.
function Get-DemoTicks([string]$path) {
    $bytes = [IO.File]::ReadAllBytes($path)
    $offset = 1072
    $last = 0
    while ($offset + 6 -le $bytes.Length) {
        $command = $bytes[$offset]
        $tick = [BitConverter]::ToInt32($bytes, $offset + 1)
        $offset += 6
        if ($command -in 1, 2) { $last = $tick; $offset += 160 }
        if ($command -in 5, 8) { $offset += 4 }
        if ($command -eq 3) { continue }
        if ($command -notin 1, 2, 4, 5, 6, 8, 9) { break }
        $offset += 4 + [BitConverter]::ToInt32($bytes, $offset)
    }
    $ticks = [BitConverter]::ToInt32($bytes, 1060)
    $frames = [math]::Max(1, [BitConverter]::ToInt32($bytes, 1064))
    return $ticks, $last, [math]::Ceiling($ticks / $frames)
}

# whole and signed, so with every byte it had when it was signed at its stop. the last packet is up to a frame before
# the end: a few ticks on a slow computer.
$validator = Join-Path $Build $(if ($IsLinux) { 'demo_validator' } else { 'demo_validator.exe' })
function Test-Whole([IO.FileInfo]$demo) {
    $ticks = Get-DemoTicks $demo.FullName
    & $validator --allow-development $demo.FullName | Out-Null
    $signed = $LASTEXITCODE -eq 0
    $short = $ticks[0] - $ticks[1]
    $whole = $signed -and $ticks[1] -gt 0 -and $short -ge 0 -and $short -le $ticks[2] + 1
    Write-Host "$($demo.Name): $($ticks[0]) ticks, $short short, $($ticks[2]) a frame, signed $signed, whole $whole"
    return $whole
}

# every filed demo.
$demos = @(Get-ChildItem -LiteralPath (Join-Path $data 'demos') -Filter '*.dem' -File | Sort-Object LastWriteTime)
$broken = @($demos | Where-Object { -not (Test-Whole $_) } | ForEach-Object { $_.Name })
$finished = @($demos | Where-Object { $_.Name -notmatch '_reset\.dem$' })
Test-Check 'each of the six finishes has a demo of its own' ($finished.Count -eq 6) "$($finished.Count) demos"
Test-Check 'every filed demo is whole' ($broken.Count -eq 0) "broken: $($broken -join ', ')"
$left = @(Get-ChildItem -LiteralPath (Join-Path $data 'demos/recording') -File -ErrorAction SilentlyContinue)
Test-Check 'no recording is left without an end' ($left.Count -eq 0) "left: $($left.Name -join ', ')"

# the lines after an echo, which ends with a space in the log.
function Get-Since([string]$marker) {
    $index = [Array]::FindIndex([string[]]$log, [Predicate[string]] { param($line) $line.Trim() -eq $marker })
    if ($index -lt 0) { return @() }
    return $log | Select-Object -Skip ($index + 1)
}

# the player's own demo, in the game's folder: as long as at its stop, whole, and nothing else there.
$own = @(Get-ChildItem -LiteralPath (Join-Path $data 'recorded') -File -ErrorAction SilentlyContinue)
Test-Check "the player's folder has their demo alone" (($own.Name -join ', ') -eq 'own.dem') ($own.Name -join ', ')
$stopped = Get-Since 'STOP own' | Select-String -Pattern 'event demo_stop .*ticks=(\d+)' | Select-Object -First 1
$ticks = if ($stopped) { [int]$stopped.Matches[0].Groups[1].Value } else { -1 }
$now = if ($own) { (Get-DemoTicks $own[0].FullName)[0] } else { 0 }
Test-Check "the player's own demo is as they stopped it" (
    $ticks -gt 200 -and $now -eq $ticks -and (Test-Whole $own[0])
) "$ticks ticks at the stop, $now now"

# the savestate that needed the demo's file is gone, and the player is told so once.
$told = @($log | Where-Object { $_ -match 'savestates saved while .*own\.dem was recording are gone' }).Count
$after = @(Get-Since 'LOAD own' | Where-Object { $_ -match 'savestate (\d)' } | Select-Object -First 2)
Test-Check 'the savestate from inside it is gone, the one from before it loads' (
    $told -eq 1 -and $after.Count -eq 2 -and $after[0] -notmatch 'loaded in' -and $after[1] -match 'savestate 3 loaded in'
) "told $told times; $($after -join '; ')"

if ($failed -or $KeepData) {
    Write-Host "user data kept in $data"
} else {
    Remove-Item -LiteralPath $data -Recurse -Force -ErrorAction Continue
}
if ($failed) { exit 1 }
Write-Host 'PASS'
exit 0

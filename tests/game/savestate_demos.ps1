#!/usr/bin/env pwsh
# Demos around a savestate load: a savestate taken while a demo records is loaded after that demo
# was finished, after a restart and after a death, with auto demos and with the player's own
# `record`. Checks that every finished attempt, also the one after a normal restart, has a demo of
# its own that is whole (signed, and as long as its header says), that no recording is left without
# an end, and that the player's own demo stays as they stopped it. Exit code 0 on PASS.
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

# the player's own recording, stopped after the savestate, then loaded back into.
$lines += 'p2sr_feature auto_demos 0', 'p2sr_restart full', $started, 'record own', 'p2sr_wait_seconds 2' | ForEach-Object { $_ }
$lines += 'p2sr_savestate save 2', 'p2sr_wait_seconds 2', 'echo STOP own', 'stop', 'p2sr_wait 10'
$lines += 'p2sr_savestate load 2', 'p2sr_wait_seconds 1', 'p2sr_feature auto_demos 1'
$lines += 'p2sr_restart full', $started, 'echo FINISH 6', $finish | ForEach-Object { $_ }

# what the player's own demo holds now, and how long it plays.
$lines += 'echo LIST own', 'listdemo own', 'disconnect', 'p2sr_wait 120', 'echo PLAY own', 'playdemo own', 'p2sr_wait_seconds 12'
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

# every filed demo, whole and signed. the last packet is up to a frame before the end: a few ticks on a slow computer.
$validator = Join-Path $Build $(if ($IsLinux) { 'demo_validator' } else { 'demo_validator.exe' })
$demos = @(Get-ChildItem -LiteralPath (Join-Path $data 'demos') -Filter '*.dem' -File | Sort-Object LastWriteTime)
$broken = @()
foreach ($demo in $demos) {
    $ticks = Get-DemoTicks $demo.FullName
    & $validator --allow-development $demo.FullName | Out-Null
    $signed = $LASTEXITCODE -eq 0
    $short = $ticks[0] - $ticks[1]
    $whole = $signed -and $ticks[1] -gt 0 -and $short -ge 0 -and $short -le $ticks[2] + 1
    Write-Host "$($demo.Name): $($ticks[0]) ticks, $short short, $($ticks[2]) a frame, signed $signed, whole $whole"
    if (-not $whole) { $broken += $demo.Name }
}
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

# the first number a pattern finds after an echo, or -1.
function Get-Number([string]$marker, [string]$pattern) {
    $found = Get-Since $marker | Select-String -Pattern $pattern | Select-Object -First 1
    if ($found) { return [double]$found.Matches[0].Groups[1].Value }
    return -1
}

# the player's own demo is as long as it was when they stopped it, though a load went back into it. a playback
# starts well after the recording's start, so it only has to play more than half of it.
$stopped = Get-Number 'STOP own' 'event demo_stop .*ticks=(\d+)'
$listed = Get-Number 'LIST own' '^Ticks\s*: (\d+)'
$played = Get-Number 'PLAY own' 'playback finished \( ([\d.]+) seconds'
Test-Check "the player's own demo is as they stopped it" (
    $stopped -gt 200 -and $listed -eq $stopped -and $played -gt $stopped / 60 / 2
) "$stopped ticks at the stop, $listed now, plays $played s"

if ($failed -or $KeepData) {
    Write-Host "user data kept in $data"
} else {
    Remove-Item -LiteralPath $data -Recurse -Force -ErrorAction Continue
}
if ($failed) { exit 1 }
Write-Host 'PASS'
exit 0

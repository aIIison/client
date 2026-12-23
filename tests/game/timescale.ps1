#!/usr/bin/env pwsh
# timescale: runs timescale.cfg and fails when the game time of a stretch is
# further from the wall time than -Tolerance (a fraction).
#
#   pwsh tests/game/timescale.ps1
#   pwsh tests/game/timescale.ps1 -Script tests/game/timescale_latency.cfg   (Low latency's stretches)
#   pwsh tests/game/timescale.ps1 -Script tests/game/timescale_reflex.cfg   (Reflex switched live)
#   pwsh tests/game/timescale.ps1 -Folder <a kept user data folder>   (only the report)
param(
    [string]$Build = '',
    [string]$Game = '',
    [string]$Folder = '',
    [string]$Script = '',
    # settings.ini lines the run's user data folder starts with, for settings
    # read at the start (the Video page's NVIDIA Reflex)
    [string[]]$Config = @(),
    [double]$Tolerance = 0.002,
    # keep the run's user data folder after a pass
    [switch]$KeepData
)

# How it measures:
# timescale: runs tests/game/timescale.cfg through scripts/game_test.ps1
# and prints, for each stretch, the ticks the game simulated against the wall
# time that passed: game time / wall time, which is 1 in the stock game. Fails
# when a stretch is further from 1 than -Tolerance (a fraction).
#
# The wall time is the client's log clock at the two echo steps (milliseconds);
# the ticks come from the frame line p2sr_debug_events 2 prints on the frame
# after each echo. Both ends are read the same way, so each stretch is off by
# at most a tick (1/60 s) and the log clock's step.
#
# The engine counts a frame as at most 100 ms of game time (Host_AccumulateTime,
# stock), so a game that gets no CPU for seconds loses that time. The test game
# runs below normal priority (scripts/lib/game_launcher.cs), and other work on
# the machine (a build) can starve it for several seconds a frame. The
# frame lines stay on through each stretch, so the time frames spent over the
# ceiling is taken off the wall time and shown as "stalled s"; game/wall is
# measured over the rest.

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
. (Join-Path $repo 'scripts/lib/test_settings.ps1')

$own = -not $Folder
if ($own) {
    $arguments = @{
        Script = $(if ($Script) { $Script } else { Join-Path $PSScriptRoot 'timescale.cfg' })
        KeepData = $true
        TimeoutSeconds = 400
    }
    if ($Build) { $arguments.Build = $Build }
    if ($Game) { $arguments.Game = $Game }
    if ($Config) {
        $arguments.DataFolder = Join-Path (
            [IO.Path]::GetTempPath()
        ) (
            "p2sr-test-data-" + [guid]::NewGuid().ToString('N')
        )
        New-Item -ItemType Directory -Force -Path $arguments.DataFolder | Out-Null
        Write-TestSettings $arguments.DataFolder $Config
    }
    $output = & (Join-Path $repo 'scripts/game_test.ps1') @arguments 6>&1 | ForEach-Object { "$_" }
    $output | ForEach-Object { Write-Host $_ }
    if ($LASTEXITCODE -ne 0) {
        Write-Host 'FAIL: the game test itself failed'
        exit 1
    }
    $kept = $output |
        ForEach-Object { [regex]::Match($_, 'user data kept in (.+)$') } |
        Where-Object Success |
        Select-Object -Last 1
    $Folder = $kept.Groups[1].Value.Trim()
}

$console = Join-Path $Folder 'logs/console.log'
$test = Join-Path $Folder 'logs/test.log'
$clientLog = Get-ChildItem -LiteralPath (Join-Path $Folder 'logs') -Filter '*.log' |
    Where-Object { Select-String -LiteralPath $_.FullName -Pattern 'test: echo timescale' -Quiet } |
        Select-Object -First 1
if (-not (Test-Path -LiteralPath $console) -or -not $clientLog) {
    Write-Host "FAIL: no console.log or client log with the steps in $Folder"
    exit 1
}

# wall clock of each "timescale <name> <start|end>" step.
$wall = @{}
foreach ($line in Get-Content -LiteralPath $clientLog.FullName) {
    $match = [regex]::Match($line, '^(\d\d):(\d\d):(\d\d)\.(\d\d\d) .*test: echo timescale (\S+) (start|end)$')
    if ($match.Success) {
        $seconds = [int]$match.Groups[1].Value * 3600 + [int]$match.Groups[2].Value * 60 + [int]$match.Groups[3].Value + [int]$match.Groups[4].Value / 1000.0
        $wall["$($match.Groups[5].Value) $($match.Groups[6].Value)"] = $seconds
    }
}

# the first frame line after each echoed marker in console.log, and the
# frames between them: the time they spent over the engine's 100 ms ceiling
# and the longest.
$ticks = @{}
$frames = @{}
$stalled = @{}
$longest = @{}
$pending = $null
$within = $null
foreach ($line in Get-Content -LiteralPath $console) {
    $marker = [regex]::Match($line, '^timescale (\S+) (start|end)\s*$')
    if ($marker.Success) {
        $pending = "$($marker.Groups[1].Value) $($marker.Groups[2].Value)"
        continue
    }
    $frame = [regex]::Match($line, 'event frame frame=(\d+) dt=([\d.]+) .* tick=(\d+) ')
    if (-not $frame.Success) { continue }
    $name = $within
    if ($pending) {
        $frames[$pending] = [long]$frame.Groups[1].Value
        $ticks[$pending] = [long]$frame.Groups[3].Value
        $name = $pending -replace ' (start|end)$', ''
        $within = $(if ($pending -like '* start') { $name } else { $null })
        if ($pending -like '* start') { $stalled[$name] = 0.0; $longest[$name] = 0.0; $name = $null }
        $pending = $null
    }
    if ($name) {
        $seconds = [double]$frame.Groups[2].Value
        $stalled[$name] += [math]::Max(0.0, $seconds - 0.1)
        $longest[$name] = [math]::Max($longest[$name], $seconds)
    }
}

$failed = $false
$anyStall = $false
$names = $wall.Keys | Where-Object { $_ -like '* start' } | ForEach-Object { $_ -replace ' start$', '' } |
    Sort-Object { $wall["$_ start"] }
if (-not $names) {
    Write-Host 'FAIL: no stretches found'
    exit 1
}

Write-Host (
    '{0,-16} {1,9} {2,9} {3,10} {4,7} {5,9} {6,8} {7,10}' -f 'stretch', 'wall s', 'stalled s', 'longest ms',
        'ticks', 'game s', 'fps', 'game/wall'
)

# one row a stretch.
foreach ($name in $names) {
    if (
        -not $wall.ContainsKey("$name end") -or
            -not $ticks.ContainsKey("$name start") -or
            -not $ticks.ContainsKey("$name end")
    ) {
        Write-Host "FAIL: $name is missing a start or an end"
        $failed = $true
        continue
    }
    $seconds = $wall["$name end"] - $wall["$name start"]
    if ($seconds -lt 0) { $seconds += 86400 }
    $count = $ticks["$name end"] - $ticks["$name start"]
    $fps = ($frames["$name end"] - $frames["$name start"]) / $seconds
    $lost = [double]$stalled[$name]

    # at least 10 s left to measure, where a tick (1/60 s) is under the tolerance.
    $measured = $seconds - $lost
    $ratio = ($count / 60.0) / $measured
    $ok = $measured -ge 10 -and [math]::Abs($ratio - 1) -le $Tolerance
    if (-not $ok) { $failed = $true }
    if ($lost -gt 0) { $anyStall = $true }
    Write-Host (
        '{0,-16} {1,9:N3} {2,9:N3} {3,10:F0} {4,7} {5,9:N3} {6,8:N1} {7,10:N5} {8}' -f $name, $seconds, $lost, (
            1000 * [double]$longest[$name]
        ), $count, (
            $count / 60.0
        ), $fps, $ratio, $(
            if ($ok) { 'ok' } else { 'FAIL' }
        )
    )
}

if ($anyStall) {
    Write-Host 'note: some frames took over 100 ms; the engine counts each as 100 ms, so that time is left out (stalled s). Something else on the machine held the game back.'
}

if ($failed) { exit 1 }
if ($own -and -not $KeepData) { Remove-Item -LiteralPath $Folder -Recurse -Force -ErrorAction Continue }
Write-Host 'PASS'
exit 0

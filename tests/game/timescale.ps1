#!/usr/bin/env pwsh
# timescale (#580): runs tests/game/timescale.cfg through scripts/game_test.ps1
# and prints, for each stretch, the ticks the game simulated against the wall
# time that passed: game time / wall time, which is 1 in the stock game. Fails
# when a stretch is further from 1 than -Tolerance (a fraction).
#
# The wall time is the client's log clock at the two echo steps (milliseconds);
# the ticks come from the frame line p2sr_debug_events 2 prints on the frame
# after each echo. Both ends are read the same way, so each stretch is off by
# at most a tick (1/60 s) and the log clock's step.
#
#   pwsh tests/game/timescale.ps1
#   pwsh tests/game/timescale.ps1 -Script tests/game/timescale_latency.cfg   (#1168's stretches)
#   pwsh tests/game/timescale.ps1 -Script tests/game/timescale_reflex.cfg -Config "video_reflex = boost"   (#1180)
#   pwsh tests/game/timescale.ps1 -Folder <a kept user data folder>   (only the report)
param(
    [string]$Build = '',
    [string]$Game = '',
    [string]$Folder = '',
    [string]$Script = '',
    # config.ini lines the run's user data folder starts with, for settings
    # read at the start (the Video page's NVIDIA Reflex, #1180)
    [string[]]$Config = @(),
    [double]$Tolerance = 0.002
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)

if (-not $Folder) {
    $arguments = @{ Script = $(if ($Script) { $Script } else { Join-Path $PSScriptRoot 'timescale.cfg' }); KeepData = $true; TimeoutSeconds = 400 }
    if ($Build) { $arguments.Build = $Build }
    if ($Game) { $arguments.Game = $Game }
    if ($Config) {
        $arguments.DataFolder = Join-Path ([IO.Path]::GetTempPath()) ("p2sr-test-data-" + [guid]::NewGuid().ToString('N'))
        New-Item -ItemType Directory -Force -Path $arguments.DataFolder | Out-Null
        [IO.File]::WriteAllText((Join-Path $arguments.DataFolder 'config.ini'), "version = 2`n" + (($Config | ForEach-Object { "$_`n" }) -join ''))
    }
    $output = & (Join-Path $repo 'scripts/game_test.ps1') @arguments 6>&1 | ForEach-Object { "$_" }
    $output | ForEach-Object { Write-Host $_ }
    if ($LASTEXITCODE -ne 0) {
        Write-Host 'FAIL: the game test itself failed'
        exit 1
    }
    $kept = $output | ForEach-Object { [regex]::Match($_, 'user data kept in (.+)$') } | Where-Object Success | Select-Object -Last 1
    $Folder = $kept.Groups[1].Value.Trim()
}

$console = Join-Path $Folder 'logs/console.log'
$test = Join-Path $Folder 'logs/test.log'
$clientLog = Get-ChildItem -LiteralPath (Join-Path $Folder 'logs') -Filter '*.log' |
    Where-Object { Select-String -LiteralPath $_.FullName -Pattern 'test: echo timescale' -Quiet } | Select-Object -First 1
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

# the first frame line after each echoed marker in console.log.
$ticks = @{}
$frames = @{}
$pending = $null
foreach ($line in Get-Content -LiteralPath $console) {
    $marker = [regex]::Match($line, '^timescale (\S+) (start|end)\s*$')
    if ($marker.Success) {
        $pending = "$($marker.Groups[1].Value) $($marker.Groups[2].Value)"
        continue
    }
    $frame = [regex]::Match($line, 'event frame frame=(\d+) .* tick=(\d+) ')
    if ($frame.Success -and $pending) {
        $frames[$pending] = [long]$frame.Groups[1].Value
        $ticks[$pending] = [long]$frame.Groups[2].Value
        $pending = $null
    }
}

$failed = $false
$names = $wall.Keys | Where-Object { $_ -like '* start' } | ForEach-Object { $_ -replace ' start$', '' } |
    Sort-Object { $wall["$_ start"] }
if (-not $names) {
    Write-Host 'FAIL: no stretches found'
    exit 1
}
Write-Host ('{0,-16} {1,9} {2,7} {3,9} {4,8} {5,10}' -f 'stretch', 'wall s', 'ticks', 'game s', 'fps', 'game/wall')
foreach ($name in $names) {
    if (-not $wall.ContainsKey("$name end") -or -not $ticks.ContainsKey("$name start") -or -not $ticks.ContainsKey("$name end")) {
        Write-Host "FAIL: $name is missing a start or an end"
        $failed = $true
        continue
    }
    $seconds = $wall["$name end"] - $wall["$name start"]
    if ($seconds -lt 0) { $seconds += 86400 }
    $count = $ticks["$name end"] - $ticks["$name start"]
    $fps = ($frames["$name end"] - $frames["$name start"]) / $seconds
    $ratio = ($count / 60.0) / $seconds
    $ok = [math]::Abs($ratio - 1) -le $Tolerance
    if (-not $ok) { $failed = $true }
    Write-Host ('{0,-16} {1,9:N3} {2,7} {3,9:N3} {4,8:N1} {5,10:N5} {6}' -f $name, $seconds, $count, ($count / 60.0), $fps, $ratio, $(if ($ok) { 'ok' } else { 'FAIL' }))
}
if ($failed) { exit 1 }
Write-Host 'PASS'
exit 0

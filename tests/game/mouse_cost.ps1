#!/usr/bin/env pwsh
# what a fast mouse costs the game's main thread on Linux, with "Mouse on its own thread" off and on
# (docs/re/raw_mouse.md, "Linux: what a fast mouse costs"). a hidden game gets the reports of a made-up mouse at 0,
# 1000, 4000 and 8000 a second from a library preloaded into it (mouse_feed_linux.cpp, the build's mouse_feed.so);
# nobody needs a mouse, and no mouse is moved.
# Each stage also shows the raw reports left to deliver at the cutoff and after settling, the movement
# read during settling and the movement still in the launcher. SDL totals include each pump's 101st event.
# Prints each rate's cost, and checks that the game read every count that was sent, that the thread makes a fast
# mouse cheaper and that it then costs less than 1 % of the main thread. Exit code 0 when every check holds.
# Without the thread the stock launcher loses the 101st event of a pump (#2225): those may be missing, nothing else.
#
#   pwsh tests/game/mouse_cost.ps1
param(
    [string]$Build = '',
    [string]$Game = ''
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
. (Join-Path $repo 'scripts/lib/game_process.ps1')
if ($onWindows) { throw 'this test is for Linux: on Windows the game reads the mouse another way.' }
if (-not $Build) { $Build = Get-BuildFolder }
if (-not $Game) { $Game = Find-GameRoot }
$Build = (Resolve-Path -LiteralPath $Build).Path

# the game, until its script has ended.
$id = [guid]::NewGuid().ToString('N')
$data = Join-Path ([IO.Path]::GetTempPath()) "p2sr-test-mouse-$($id.Substring(0, 8))"
$result = Join-Path $data 'mouse_cost.txt'
$log = Join-Path $data 'logs/test.log'
New-Item -ItemType Directory -Force -Path (Join-Path $data 'logs') | Out-Null
Initialize-TestConfig -UserData $data -FpsMax 300
$lines = @()
$ended = $false
try {
    $started = Start-BackgroundGame -GameRoot $Game -Boot (Join-Path $Build 'p2sr') -Job "mouse-$($id.Substring(0, 8))" -HoldMouse `
        -Environment @{ LD_PRELOAD = (Join-Path $Build 'mouse_feed.so'); P2SR_MOUSE_FEED = $result; P2SR_INSTANT_ANSWER = 'without' } `
        -ArgumentList @('-p2sr_data', $data, '-p2sr_test', (Join-Path $PSScriptRoot 'mouse_cost.cfg'))
    try {
        $deadline = (Get-Date).AddSeconds(400)
        while (-not $ended -and (Get-Date) -lt $deadline -and (Test-BackgroundGameRunning $started)) {
            Start-Sleep -Milliseconds 500
            $ended = (Test-Path -LiteralPath $log) -and (Select-String -LiteralPath $log -Pattern 'test PASS' -Quiet)
        }
    } finally {
        Stop-BackgroundGame $started
    }
    if (Test-Path -LiteralPath $result) { $lines = @(Get-Content -LiteralPath $result) }
} finally {
    Remove-Item -LiteralPath $data -Recurse -Force -ErrorAction SilentlyContinue
}

# one line of mouse_feed_linux.cpp's: "thread=1 rate=8000 main_ms=… … sent=x,y read=x,y", the times in ms a second.
$stages = foreach ($line in $lines) {
    $values = @{}
    foreach ($pair in $line -split ' ') { $name, $value = $pair -split '=', 2; $values[$name] = $value }
    [pscustomobject]@{
        Thread = $values.thread -eq '1'
        Rate = [int]$values.rate
        Input = [double]$values.pump_ms + [double]$values.poll_ms + [double]$values.hand_out_ms
        Main = [double]$values.main_ms
        MouseThread = [double]$values.thread_ms
        AllRead = $values.sent -and $values.sent -eq $values.read
        Waiting = $values.waiting
        Late = $values.late
        Pending = $values.pending
        Polled = $values.polled
        OverLimit = $values.over_limit
        Sent = $values.sent
        Read = $values.read
        Counts = "$($values.sent) sent, $($values.read) read"
    }
}

function Get-Mean([bool]$Thread, [int]$Rate, [string]$What) {
    $values = @($stages | Where-Object { $_.Thread -eq $Thread -and $_.Rate -eq $Rate } | ForEach-Object { $_.$What })
    if (-not $values) { return [double]::NaN }
    return ($values | Measure-Object -Average).Average
}

# what a rate adds to the main thread's input, in ms a second.
function Get-Extra([bool]$Thread, [int]$Rate) {
    return (Get-Mean $Thread $Rate 'Input') - (Get-Mean $Thread 0 'Input')
}

# the counts the game read and those the stock launcher dropped, "x,y", are the ones that were sent.
function Test-OnlyLauncherLosses($Stage) {
    $sent, $read = $Stage.Sent, $Stage.Read | ForEach-Object { , [long[]]($_ -split ',') }
    $dropped = [long[]]($Stage.OverLimit -split ',')
    return $read[0] + $dropped[1] -eq $sent[0] -and $read[1] + $dropped[2] -eq $sent[1]
}

foreach ($stage in $stages) {
    '{0,-3} {1,5}/s  input {2,7:n3} ms/s  all of the main thread {3,8:n3} ms/s  mouse thread {4,8:n3} ms/s  {5}' -f `
        $(if ($stage.Thread) { 'on' } else { 'off' }), $stage.Rate, $stage.Input, $stage.Main, $stage.MouseThread, $stage.Counts
    '    feed waiting (stop, settled) {0}  read while settling {1}  launcher pending {2}' -f `
        $stage.Waiting, $stage.Late, $stage.Pending
    if (-not $stage.Thread) {
        '    SDL motion (reports, x, y) {0}  of which event 101 in a pump {1}' -f $stage.Polled, $stage.OverLimit
    }
}
foreach ($rate in 1000, 4000, 8000) {
    $off = Get-Extra $false $rate
    $on = Get-Extra $true $rate
    '{0,5}/s adds {1:n2} ms/s ({2:n2} us a report) with the row off, {3:n2} ms/s ({4:n2} us) with it on' -f `
        $rate, $off, ($off * 1000 / $rate), $on, ($on * 1000 / $rate)
}

$checks = [ordered]@{
    'the game ran to the end'                      = $ended
    'both rounds of both settings ran'             = @($stages).Count -eq 16
    'the thread reads every count that was sent'   = $stages -and @($stages | Where-Object { $_.Thread -and -not $_.AllRead }).Count -eq 0
    'without it only 101st events are missing'     = $stages -and @($stages | Where-Object { -not $_.Thread -and -not (Test-OnlyLauncherLosses $_) }).Count -eq 0
    'the thread makes 8000 reports a second cheaper' = (Get-Extra $true 8000) -lt (Get-Extra $false 8000)
    'they cost under 1 % of the main thread then'  = (Get-Extra $true 8000) -lt 10
}
$failed = 0
foreach ($name in $checks.Keys) {
    '{0}  {1}' -f $(if ($checks[$name]) { 'ok  ' } else { $failed++; 'FAIL' }), $name
}
exit $(if ($failed) { 1 } else { 0 })

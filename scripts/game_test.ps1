#!/usr/bin/env pwsh
# Runs one in-game check without getting in the way of whoever uses this
# computer: starts Portal 2 through the boot binary with -p2sr_test <script>,
# hidden, muted and unfocused (Windows) or under a headless compositor
# (Linux), waits for the result the client writes to its log, and closes the
# game it started. Exit code 0 on PASS, 1 on FAIL or timeout, 2 when the run
# couldn't start. See docs/testing.md.
#
#   pwsh scripts/game_test.ps1 -Script tests/game/smoke.cfg
param(
    [Parameter(Mandatory = $true)][string]$Script,
    [string]$Build = '',
    [string]$Game = '',
    [int]$TimeoutSeconds = 300,
    # keep the run's user data folder (logs) for a look afterwards
    [switch]$KeepData,
    # use this user data folder instead of a new one, and keep it: two runs
    # that share it check what lasts across a game restart. a folder of the
    # test's own, never the player's.
    [string]$DataFolder = ''
)

$ErrorActionPreference = 'Stop'
# Windows PowerShell 5.1 has no $IsWindows; it only runs on Windows.
$onWindows = ($PSVersionTable.PSEdition -eq 'Desktop') -or $IsWindows
$repo = Split-Path -Parent $PSScriptRoot

# Find-GameRoot and the background launch, shared with scripts/bench.ps1.
. (Join-Path $PSScriptRoot 'lib/game_process.ps1')

$scriptPath = (Resolve-Path -LiteralPath $Script).Path
if (-not $Build) {
    $Build = if ($onWindows) { Join-Path $repo 'build/vs2022-x86/Release' } else { Join-Path $repo 'build/linux-x86' }
}
$boot = Join-Path $Build $(if ($onWindows) { 'p2sr.exe' } else { 'p2sr' })
if (-not (Test-Path -LiteralPath $boot)) { Write-Error "no boot binary at $boot; run scripts/build.ps1 first."; exit 2 }
if (-not $Game) { try { $Game = Find-GameRoot } catch { Write-Error 'Portal 2 not found; pass -Game <folder>.'; exit 2 } }

# the client's user data for this run only: its log holds the result, and
# the player's own data folder is never touched.
if ($DataFolder) {
    $KeepData = $true
    $data = $DataFolder
} else {
    $data = Join-Path ([IO.Path]::GetTempPath()) ("p2sr-test-data-" + [guid]::NewGuid().ToString('N'))
}
New-Item -ItemType Directory -Force -Path (Join-Path $data 'logs') | Out-Null
$data = (Resolve-Path -LiteralPath $data).Path
$log = Join-Path $data 'logs/test.log'
# a reused folder holds the last run's result; this run writes its own.
Remove-Item -LiteralPath $log -Force -ErrorAction SilentlyContinue
$gameArgs = @('-p2sr_data', $data, '-p2sr_test', $scriptPath)
# a profile folder of its own, so two runs on one machine never delete each other's.
$job = 'game-test-' + [guid]::NewGuid().ToString('N').Substring(0, 8)

$started = $null
$result = $null
try {
    try {
        $started = Start-BackgroundGame -GameRoot $Game -Boot $boot -ArgumentList $gameArgs -Job $job
    } catch {
        Write-Error $_.Exception.Message
        exit 2
    }
    Write-Host "started Portal 2 (pid $($started.Root)), hidden and muted"
    $deadline = (Get-Date).AddSeconds($TimeoutSeconds)
    while ((Get-Date) -lt $deadline) {
        if (Test-Path -LiteralPath $log) {
            $lines = Get-Content -LiteralPath $log
            $final = $lines | Where-Object { $_ -match '\[p2sr\] test (PASS|FAIL)' } | Select-Object -Last 1
            if ($final) { $result = $final; break }
        }
        $running = Test-BackgroundGameRunning $started
        if (-not $running) { Start-Sleep -Milliseconds 500; if (-not $result -and (Test-Path -LiteralPath $log)) { $result = (Get-Content -LiteralPath $log | Select-Object -Last 1) }; break }
        Start-Sleep -Milliseconds 500
    }
} finally {
    # only the game this script started, then its profile and data.
    if ($onWindows -and $started) {
        # the game's own console log (-condebug) from the test profile, with -KeepData.
        $console = Join-Path ([IO.Path]::GetTempPath()) "p2sr-test/$job/portal2/console.log"
        if ($KeepData -and (Test-Path -LiteralPath $console)) { Copy-Item -LiteralPath $console -Destination (Join-Path $data 'logs/console.log') }
    }
    if ($started) { Stop-BackgroundGame $started }
    if (Test-Path -LiteralPath $log) { Get-Content -LiteralPath $log | ForEach-Object { Write-Host "  $_" } }
    if ($KeepData) { Write-Host "user data kept in $data" } else { Remove-Item -LiteralPath $data -Recurse -Force -ErrorAction SilentlyContinue }
}

if ($result -match '\[p2sr\] test PASS') { Write-Host 'PASS'; exit 0 }
if ($result) { Write-Host "FAIL: $result" } else { Write-Host "FAIL: no result within $TimeoutSeconds seconds" }
exit 1

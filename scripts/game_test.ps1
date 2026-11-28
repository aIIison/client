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
    [switch]$KeepData
)

$ErrorActionPreference = 'Stop'
# Windows PowerShell 5.1 has no $IsWindows; it only runs on Windows.
$onWindows = ($PSVersionTable.PSEdition -eq 'Desktop') -or $IsWindows
$repo = Split-Path -Parent $PSScriptRoot

function Find-Game {
    # Portal 2 in any Steam library.
    $roots = @()
    if ($onWindows) {
        $steam = (Get-ItemProperty -Path 'HKCU:\Software\Valve\Steam' -Name SteamPath -ErrorAction SilentlyContinue).SteamPath
        if ($steam) { $roots += $steam }
        $roots += 'C:/Program Files (x86)/Steam'
    } else {
        $roots += "$HOME/.local/share/Steam", "$HOME/.steam/steam"
    }
    foreach ($root in $roots) {
        $libraries = @($root)
        $vdf = Join-Path $root 'steamapps/libraryfolders.vdf'
        if (Test-Path -LiteralPath $vdf) {
            foreach ($match in [regex]::Matches((Get-Content -Raw -LiteralPath $vdf), '"path"\s+"([^"]+)"')) {
                $libraries += $match.Groups[1].Value -replace '\\\\', '\'
            }
        }
        foreach ($library in $libraries) {
            $folder = Join-Path $library 'steamapps/common/Portal 2'
            $binary = if ($onWindows) { 'portal2.exe' } else { 'portal2.sh' }
            if (Test-Path -LiteralPath (Join-Path $folder $binary)) { return $folder }
        }
    }
    return $null
}

$scriptPath = (Resolve-Path -LiteralPath $Script).Path
if (-not $Build) {
    $Build = if ($onWindows) { Join-Path $repo 'build/vs2022-x86/Release' } else { Join-Path $repo 'build/linux-x86' }
}
$boot = Join-Path $Build $(if ($onWindows) { 'p2sr.exe' } else { 'p2sr' })
if (-not (Test-Path -LiteralPath $boot)) { Write-Error "no boot binary at $boot; run scripts/build.ps1 first."; exit 2 }
if (-not $Game) { $Game = Find-Game }
if (-not $Game) { Write-Error 'Portal 2 not found; pass -Game <folder>.'; exit 2 }

# the client's user data for this run only: its log holds the result, and
# the player's own data folder is never touched.
$data = Join-Path ([IO.Path]::GetTempPath()) ("p2sr-test-data-" + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Force -Path (Join-Path $data 'logs') | Out-Null
$log = Join-Path $data 'logs/test.log'
$gameArgs = @('-p2sr_data', $data, '-p2sr_test', $scriptPath)

$process = $null
$windowsPid = 0
$result = $null
try {
    if ($onWindows) {
        Add-Type -Path (Join-Path $PSScriptRoot 'lib/game_launcher.cs')
        $windowsPid = [GameLauncher]::Launch($Game, $boot, 'game-test', [string[]]$gameArgs)
        Write-Host "started Portal 2 (pid $windowsPid), hidden and muted"
    } else {
        # nothing may appear on the player's screen: a headless compositor or a virtual X server.
        $runtime = Join-Path $HOME '.local/share/Steam/ubuntu12_32/steam-runtime/run.sh'
        $command = @($boot, $runtime, (Join-Path $Game 'portal2.sh'), '-game', 'portal2', '-nosound', '-windowed', '-w', '640', '-h', '360', '-nomousegrab') + $gameArgs
        if (Get-Command gamescope -ErrorAction SilentlyContinue) {
            $command = @('gamescope', '--backend', 'headless', '-W', '640', '-H', '360', '--') + $command
        } elseif (Get-Command xvfb-run -ErrorAction SilentlyContinue) {
            $command = @('xvfb-run', '-a') + $command
        } else {
            Write-Error 'neither gamescope nor xvfb-run is installed; the game would show on screen.'
            exit 2
        }
        $env:SteamAppId = '620'
        $env:SDL_AUDIODRIVER = 'dummy'
        # DXVK would write its log into the game folder
        $env:DXVK_LOG_PATH = 'none'
        $process = Start-Process -FilePath $command[0] -ArgumentList $command[1..($command.Length - 1)] -PassThru
        Write-Host "started Portal 2 under $($command[0]) (pid $($process.Id))"
    }

    $deadline = (Get-Date).AddSeconds($TimeoutSeconds)
    while ((Get-Date) -lt $deadline) {
        if (Test-Path -LiteralPath $log) {
            $lines = Get-Content -LiteralPath $log
            $final = $lines | Where-Object { $_ -match '\[p2sr\] test (PASS|FAIL)' } | Select-Object -Last 1
            if ($final) { $result = $final; break }
        }
        $running = if ($onWindows) { [GameLauncher]::Running($windowsPid) } else { -not $process.HasExited }
        if (-not $running) { Start-Sleep -Milliseconds 500; if (-not $result -and (Test-Path -LiteralPath $log)) { $result = (Get-Content -LiteralPath $log | Select-Object -Last 1) }; break }
        Start-Sleep -Milliseconds 500
    }
} finally {
    # only the game this script started, then its profile and data.
    if ($onWindows -and $windowsPid) {
        # the game's own console log (-condebug) from the test profile, with -KeepData.
        $console = Join-Path ([IO.Path]::GetTempPath()) 'p2sr-test/game-test/portal2/console.log'
        if ($KeepData -and (Test-Path -LiteralPath $console)) { Copy-Item -LiteralPath $console -Destination (Join-Path $data 'logs/console.log') }
        [GameLauncher]::Finish($windowsPid) | Out-Null
    }
    if ($process -and -not $process.HasExited) { $process.Kill($true) }
    if (Test-Path -LiteralPath $log) { Get-Content -LiteralPath $log | ForEach-Object { Write-Host "  $_" } }
    if ($KeepData) { Write-Host "user data kept in $data" } else { Remove-Item -LiteralPath $data -Recurse -Force -ErrorAction SilentlyContinue }
}

if ($result -match '\[p2sr\] test PASS') { Write-Host 'PASS'; exit 0 }
if ($result) { Write-Host "FAIL: $result" } else { Write-Host "FAIL: no result within $TimeoutSeconds seconds" }
exit 1

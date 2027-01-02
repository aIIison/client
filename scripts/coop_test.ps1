#!/usr/bin/env pwsh
# Runs one real online coop check on this computer: a host and a guest copy of
# Portal 2, both hidden, over loopback. See docs/testing-coop.md.
#
#   pwsh scripts/coop_test.ps1 -HostScript tests/game/coop_real_host.cfg -GuestScript tests/game/coop_real_guest.cfg
# Exit code 0 on PASS, 1 on FAIL or timeout, 2 when the run could not start.
param(
    [Parameter(Mandatory = $true)][string]$HostScript,
    [Parameter(Mandatory = $true)][string]$GuestScript,
    [string]$Build = '',
    [string]$Game = '',
    # the host's listen server port (-port); the guest script connects to it.
    [int]$Port = 27215,
    # how long the host may take to say it's ready, and each whole run.
    [int]$ReadySeconds = 240,
    # the host's log line that starts the guest.
    [string]$GuestAfter = 'p2sr_coop_host_ready',
    [int]$TimeoutSeconds = 600,
    # runs in all when a game crashes before its script ends.
    [int]$Attempts = 3,
    # keep both user data folders (logs, console.log) for a look afterwards
    [switch]$KeepData,
    # start the host's game with instant savestates
    [switch]$HostInstantSavestates,
    # more of the client's switches for each side
    [string[]]$HostArguments = @(),
    [string[]]$GuestArguments = @(),
    # each side's own lines of settings.ini, such as 'fullgame_category = coop_amc'
    [string[]]$HostSettings = @(),
    [string[]]$GuestSettings = @(),
    # a bad connection between the two: how many milliseconds later a packet comes, each way, and how many percent of
    # them never do.
    [int]$Lag = 0,
    [double]$Loss = 0
)

# How the two games meet:
# Runs one real online coop check on this computer: two copies of Portal 2
# through the boot binary, a host and a guest, each hidden, muted and
# unfocused like scripts/game_test.ps1, each with its own profile, user data
# and -p2sr_test script. The guest connects to the host's listen server over
# loopback (-ip 127.0.0.1), so nothing leaves the computer and Windows
# Firewall never asks. See docs/testing-coop.md.
#
# The host script says it is ready for its guest with the command
# `echo p2sr_coop_host_ready` (once its map is loaded); the guest starts then,
# with the host's address in its own `connect` (the scripts use the default
# port below). PASS when both scripts pass. A game that crashes before its
# script ends (the NVIDIA Vulkan driver sometimes does with two copies, see
# the doc) starts the run over, up to -Attempts times. Exit code 0 on PASS,
# 1 on FAIL or timeout, 2 when the run couldn't start.

$ErrorActionPreference = 'Stop'

$repo = Split-Path -Parent $PSScriptRoot
. (Join-Path $PSScriptRoot 'lib/game_process.ps1')

# find the boot binary, the game and both scripts.
if (-not $Build) { $Build = Get-BuildFolder }

$boot = Join-Path $Build $(if ($onWindows) { 'p2sr.exe' } else { 'p2sr' })
if (-not (Test-Path -LiteralPath $boot)) {
    Write-Error "no boot binary at $boot; run scripts/build.ps1 first." -ErrorAction Continue
    exit 2
}

if (-not $Game) {
    try {
        $Game = Find-GameRoot
    } catch {
        Write-Error 'Portal 2 not found; pass -Game <folder>.' -ErrorAction Continue
        exit 2
    }
}

$HostScript = (Resolve-Path -LiteralPath $HostScript).Path
$GuestScript = (Resolve-Path -LiteralPath $GuestScript).Path

# one side: its script, user data, log, profile job and the game once started.
function New-Side([string]$Name, [string]$Script, [string[]]$Extra, [string[]]$Settings, [switch]$InstantSavestates) {
    $data = Join-Path ([IO.Path]::GetTempPath()) ("p2sr-coop-$Name-" + [guid]::NewGuid().ToString('N'))
    New-Item -ItemType Directory -Force -Path (Join-Path $data 'logs') | Out-Null
    Write-TestSettings $data $Settings
    # the scripts' waits are frames: 60 a second, unless the side's own settings name a limit.
    Initialize-TestConfig -UserData $data -FpsMax 60 -InstantSavestates:$InstantSavestates
    $job = "coop-$Name-" + [guid]::NewGuid().ToString('N').Substring(0, 8)
    [pscustomobject]@{
        Name    = $Name
        Data    = $data
        Log     = Join-Path $data 'logs/test.log'
        Job     = $job
        Args    = @('-p2sr_data', $data, '-p2sr_test', $Script) + $Extra
        # the boot step's question about instant savestates.
        Instant = if ($InstantSavestates) { 'with' } else { 'without' }
        Game    = $null
        Result  = $null
        Crashed = $false
        # how many of its script's lines for this script are done, and until when its game is held still.
        Done    = 0
        Until   = $null
    }
}

function Start-Side($Side) {
    $variables = @{ DXVK_LOG_PATH = Join-Path $Side.Data 'logs'; P2SR_INSTANT_ANSWER = $Side.Instant }
    $saved = @{}

    # these go to the new game through the environment.
    foreach ($name in $variables.Keys) {
        $saved[$name] = [Environment]::GetEnvironmentVariable($name)
        [Environment]::SetEnvironmentVariable($name, $variables[$name])
    }
    try {
        $Side.Game = Start-GameProcess -GameRoot $Game -Boot $boot -ArgumentList $Side.Args -Job $Side.Job
    } finally {
        foreach ($name in $variables.Keys) { [Environment]::SetEnvironmentVariable($name, $saved[$name]) }
    }
    $Side | Add-Member -Force Process (Get-Process -Id $Side.Game.Root)
    Write-Host "started the $($Side.Name) (pid $($Side.Game.Root)), hidden and muted"
}

# the side's last PASS or FAIL line, or a crash once its game ended without one.
function Update-Side($Side) {
    if ($Side.Result) { return }
    if (Test-Path -LiteralPath $Side.Log) {
        $final = Get-Content -LiteralPath $Side.Log |
            Where-Object { $_ -match '\[p2sr\] test (PASS|FAIL)' } |
            Select-Object -Last 1

        if ($final) {
            $Side.Result = $final
            return
        }
    }
    if ($Side.Game -and -not (Test-BackgroundGameRunning $Side.Game)) {
        $last = if (Test-Path -LiteralPath $Side.Log) { Get-Content -LiteralPath $Side.Log | Select-Object -Last 1 }
        $Side.Crashed = $true
        $Side.Result = "the $($Side.Name)'s game ended before its script did, after: $last"
    }
}

# what a side's script asks of this one with an echo: "p2sr_coop_cut <seconds>", the line between the two is dead for
# that long, and "p2sr_coop_hold <seconds>", its own game stands still, as in a slow load or a hitch.
function Invoke-SideWishes($Side) {
    if (-not $Side.Game -or $Side.Result) { return }

    if ($Side.Until -and (Get-Date) -ge $Side.Until) {
        $null = [CoopTest.Hold]::NtResumeProcess($Side.Process.Handle)
        $Side.Until = $null
    }

    $wishes = @(Select-String -LiteralPath $Side.Log -Pattern 'echo p2sr_coop_(cut|hold) ([\d.]+)' -ErrorAction SilentlyContinue)

    foreach ($wish in $wishes | Select-Object -Skip $Side.Done) {
        $what, $seconds = $wish.Matches[0].Groups[1].Value, [double]$wish.Matches[0].Groups[2].Value
        ++$Side.Done

        if ($what -eq 'cut') {
            $badLine.Cut($seconds)
        } else {
            $null = [CoopTest.Hold]::NtSuspendProcess($Side.Process.Handle)
            $Side.Until = (Get-Date).AddSeconds($seconds)
        }

        Write-Host "$(Get-Date -Format HH:mm:ss.fff) $($Side.Name): $what $seconds s"
    }
}

function Test-HostReady($Side) {
    (Test-Path -LiteralPath $Side.Log) -and [bool](Select-String -LiteralPath $Side.Log -SimpleMatch $GuestAfter -Quiet)
}

# one run: both games, their results, then both stopped and cleaned up. the
# failure text, "" on PASS; $sides tells whether a game crashed.
function Invoke-CoopRun($Sides) {
    $hostSide, $guestSide = $Sides
    $failed = ''
    try {
        Start-Side $hostSide

        # start the host and wait until it says it is ready.
        $deadline = (Get-Date).AddSeconds($ReadySeconds)
        while (-not (Test-HostReady $hostSide)) {
            Update-Side $hostSide
            if ($hostSide.Result) { return "the host finished before it was ready: $($hostSide.Result)" }
            if ((Get-Date) -ge $deadline) { return "the host wasn't ready within $ReadySeconds s" }
            Start-Sleep -Milliseconds 500
        }

        # start the guest and wait for both results.
        Start-Side $guestSide
        $deadline = (Get-Date).AddSeconds($TimeoutSeconds)
        $look = Get-Date
        while ((Get-Date) -lt $deadline) {
            foreach ($side in $Sides) { Invoke-SideWishes $side }
            if ((Get-Date) -lt $look) {
                Start-Sleep -Milliseconds 50
                continue
            }

            $look = (Get-Date).AddMilliseconds(500)
            foreach ($side in $Sides) { Update-Side $side }
            if ($hostSide.Result -and $guestSide.Result) { break }
            # one side failing ends the run.
            if (@($Sides | Where-Object { $_.Result -and $_.Result -notmatch 'test PASS' }).Count) { break }
        }

        # say why each side that didn't pass failed.
        foreach ($side in $Sides | Where-Object { $_.Result -notmatch '\[p2sr\] test PASS' }) {
            $why = "no result within $TimeoutSeconds seconds"

            if ($side.Result) {
                $why = $side.Result
            } elseif ((Get-Date) -lt $deadline) {
                $why = 'stopped when the other side ended'
            }

            if ($failed) { $failed += '; ' }
            $failed += "$($side.Name): $why"
        }
        return $failed
    } finally {
        # stop both games first.
        foreach ($side in $Sides) {
            if (-not $side.Game) { continue }
            $console = Join-Path ([IO.Path]::GetTempPath()) "p2sr-test/$($side.Job)/portal2/console.log"

            if ($KeepData -and (Test-Path -LiteralPath $console)) {
                Copy-Item -LiteralPath $console -Destination (Join-Path $side.Data 'logs/console.log')
            }

            Stop-BackgroundGame $side.Game
        }

        # then show their logs and delete their data.
        foreach ($side in $Sides) {
            if (Test-Path -LiteralPath $side.Log) {
                Write-Host "$($side.Name):"
                Get-Content -LiteralPath $side.Log | ForEach-Object { Write-Host "  $_" }
            }

            if ($KeepData) {
                Write-Host "$($side.Name) user data kept in $($side.Data)"
            } else {
                Remove-Item -LiteralPath $side.Data -Recurse -Force -ErrorAction Continue
            }
        }
    }
}

try {
    # both copies are this run's: no other Portal 2 may run beside them.
    Wait-NoOtherGame
    Wait-SteamReady
} catch {
    Write-Error $_.Exception.Message -ErrorAction Continue
    exit 2
}
$env:SteamAppId = '620'
$env:SteamGameId = '620'

Add-Type -Namespace CoopTest -Name Hold -MemberDefinition @'
[DllImport("ntdll.dll")] public static extern int NtSuspendProcess(IntPtr process);
[DllImport("ntdll.dll")] public static extern int NtResumeProcess(IntPtr process);
'@

# the guest's packets go to the bad line then, and the host is behind it.
$badLine = $null
$hostPort = $Port
$cuts = [bool](Select-String -LiteralPath $HostScript, $GuestScript -SimpleMatch 'p2sr_coop_cut' -Quiet)
if ($Lag -or $Loss -or $cuts) {
    Add-Type -Path (Join-Path $PSScriptRoot 'lib/bad_line.cs')
    $hostPort = $Port + 1
    $badLine = New-Object BadLine $Port, $hostPort, $Lag, $Loss
}

# run, and run again only when a game crashed.
try {
    for ($attempt = 1; $attempt -le $Attempts; ++$attempt) {
        $hostSwitches = @('-port', "$hostPort") + $HostArguments
        $sides = @(
            (New-Side 'host' $HostScript $hostSwitches $HostSettings -InstantSavestates:$HostInstantSavestates),
            (New-Side 'guest' $GuestScript $GuestArguments $GuestSettings)
        )
        $failed = Invoke-CoopRun $sides

        if (-not $failed) {
            Write-Host 'PASS'
            exit 0
        }

        if (-not @($sides | Where-Object Crashed).Count -or $attempt -eq $Attempts) { break }
        Write-Host "a game crashed (run $attempt of $Attempts): $failed; starting over"
    }
} finally {
    if ($badLine) { $badLine.Dispose() }
}
Write-Host "FAIL: $failed"
exit 1

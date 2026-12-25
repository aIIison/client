#!/usr/bin/env pwsh
# Quits the game, hidden: right after its start, from the main menu, from a level with the pause menu open and from a
# split screen game, each a few times. Every game has to end by itself, without a crash, and stop the client to the end.
# On Linux its graphics device has to go with it: one that something of the client's still holds goes only after the
# connection to the X server has closed, and a driver can crash then. On Windows the device has to stay until the process
# ends (docs/re/renderer.md). Exit code 0 when every check holds, 2 when it can't run.
#
#   pwsh tests/game/quit.ps1 [-Times 2] [-From menu] [-KeepData]
#
# A game that fails a check leaves its data folder, with the client's logs in it; -KeepData keeps them all.
param(
    [string]$Build = '',
    [string]$Game = '',
    # how often each of them starts and quits.
    [int]$Times = 2,
    [ValidateSet('all', 'start', 'menu', 'level', 'splitscreen')][string]$From = 'all',
    # for one game: the test mode's own limit is 300 s.
    [int]$TimeoutSeconds = 360,
    [switch]$KeepData
)

$ErrorActionPreference = 'Stop'
$onWindows = ($PSVersionTable.PSEdition -eq 'Desktop') -or $IsWindows
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
. (Join-Path $repo 'scripts/lib/game_process.ps1')

if (-not $Build) { $Build = Join-Path $repo $(if ($onWindows) { 'build/vs2022-x86/Release' } else { 'build/linux-x86/Release' }) }
$boot = Join-Path $Build $(if ($onWindows) { 'p2sr.exe' } else { 'p2sr' })
if (-not (Test-Path -LiteralPath $boot)) { Write-Host "no boot binary at $boot; run scripts/build.ps1 first"; exit 2 }
$boot = (Resolve-Path -LiteralPath $boot).Path
if (-not $Game) { try { $Game = Find-GameRoot } catch { Write-Host 'Portal 2 not found; pass -Game <folder>.'; exit 2 } }

# what each does before it quits: DXVK still builds pipelines right after the start, and the screens, the blurred
# backdrop, the HUD and the partner's view all make something on the device.
$started = 'p2sr_wait_event level_start 180', 'p2sr_wait 120'
$steps = [ordered]@{
    start       = @('p2sr_wait 1')
    menu        = @('p2sr_wait 60')
    level       = @('p2sr_wait 30', 'map sp_a1_intro3') + $started + @('p2sr_pause', 'p2sr_wait 60')
    splitscreen = @('p2sr_wait 30', 'ss_map mp_coop_doors') + $started
}
$places = if ($From -eq 'all') { @($steps.Keys) } else { @($From) }

# starts the game and waits until it has quit by itself.
function Invoke-Quit([string[]]$lines) {
    $data = Join-Path ([IO.Path]::GetTempPath()) ('p2sr-test-data-' + [guid]::NewGuid().ToString('N'))
    $log = Join-Path $data 'logs/p2sr.log'
    New-Item -ItemType Directory -Force -Path (Split-Path -Parent $log) | Out-Null
    Initialize-TestConfig -UserData $data -FpsMax 60

    $script = Join-Path $data 'quit.cfg'
    Set-Content -LiteralPath $script -Value (($lines + 'quit') -join "`n") -Encoding ASCII
    $job = 'quit-' + [guid]::NewGuid().ToString('N').Substring(0, 8)
    $running = $null
    try {
        $running = Start-BackgroundGame -GameRoot $Game -Boot $boot -ArgumentList '-p2sr_data', $data, '-p2sr_test', $script -Job $job

        # an object made while the game runs knows its exit code later, and waits until the whole process is gone.
        $process = Get-Process -Id $running.Root
        $null = $process.Handle
        $ended = $process.WaitForExit($TimeoutSeconds * 1000)
        $gone = (Get-Date).TimeOfDay
        $exitCode = if ($ended) { $process.ExitCode }
    } finally {
        if ($running) { Stop-BackgroundGame $running }
    }

    # each line of the log starts with the time of day.
    $text = [string](Get-Content -LiteralPath $log -Raw -ErrorAction SilentlyContinue)
    $seconds = if ($text -match '(?m)^(\S+) .*test: quit') { ($gone - [timespan]$Matches[1]).TotalSeconds }

    return [pscustomobject]@{ Data = $data; Log = $text; Ended = $ended; ExitCode = $exitCode; Seconds = $seconds }
}

$failures = 0
$device = if ($onWindows) { 'the graphics device outlived the game' } else { 'the graphics device went with the game' }
foreach ($place in $places) {
    for ($time = 1; $time -le $Times; $time++) {
        $run = Invoke-Quit $steps[$place]
        $wrong = @(
            if (-not $run.Ended) { "it had to be ended after $TimeoutSeconds s" }
            if ($run.ExitCode) { "it ended with exit code $($run.ExitCode)" }
            if ($run.Log -match 'test FAIL: .*') { $Matches[0].Trim() }
            if ($run.Log -notmatch 'client stopped: everything is saved') { 'the client didn''t stop to the end' }
            if ($run.Log -notmatch $device) { "the log doesn't say ""$device""" }
        )
        if ($wrong) {
            Write-Host "FAIL: $place ${time}: $($wrong -join ', ')"; $failures++
        } else {
            Write-Host ('ok: {0} {1}: whole, gone {2:0.0} s after quit' -f $place, $time, $run.Seconds)
        }

        if ($wrong -or $KeepData) { Write-Host "    its data folder: $($run.Data)" } else { Remove-Item -LiteralPath $run.Data -Recurse -Force -ErrorAction Continue }
    }
}

if ($failures) { Write-Host "FAIL ($failures)"; exit 1 }
Write-Host 'PASS'
exit 0

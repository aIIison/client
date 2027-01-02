#!/usr/bin/env pwsh
# Starts the build that players get, which has no test mode for scripts/game_test.ps1, and plays a little of it over the
# game's net console: a challenge mode chamber starts, restarts and the game quits by itself. The client may have no
# problem under "issues:" in p2sr_status, and has to save everything at the end. It runs hidden and muted, as game_test.ps1 does,
# with a data folder of its own. No chamber is finished, so nothing can go to the boards. Exit code 0 when every check
# holds, 1 when one doesn't, 2 when it can't run. See docs/releasing.md.
#
#   pwsh scripts/smoke_player.ps1 -Build <the extracted package, or the folder of a -Player build>
param(
    [string]$Build = '',
    [string]$Game = '',
    # keep the run's user data folder for a look afterwards. a run that fails keeps it too.
    [switch]$KeepData
)

$ErrorActionPreference = 'Stop'
$onWindows = ($PSVersionTable.PSEdition -eq 'Desktop') -or $IsWindows
. (Join-Path $PSScriptRoot 'lib/game_process.ps1')
. (Join-Path $PSScriptRoot 'lib/netcon.ps1')
. (Join-Path $PSScriptRoot 'lib/test_checks.ps1')
. (Join-Path $PSScriptRoot 'lib/test_mode.ps1')

$chamber = 'sp_a1_intro3'

# the build, and is it a player's?
if (-not $Build) { $Build = Get-BuildFolder }
$boot = Join-Path $Build $(if ($onWindows) { 'p2sr.exe' } else { 'p2sr' })
$core = Join-Path $Build $(if ($onWindows) { 'p2sr_core.dll' } else { 'p2sr_core.so' })
foreach ($file in $boot, $core) {
    if (-not (Test-Path -LiteralPath $file)) { Write-Host "no $file; run scripts/build.ps1 -Player first"; exit 2 }
}
if (Test-InGameTests $core) { Write-Host "$core has the test mode, so it isn't what players get; run scripts/build.ps1 -Player first"; exit 2 }
$boot = (Resolve-Path -LiteralPath $boot).Path
if (-not $Game) { try { $Game = Find-GameRoot } catch { Write-Host 'Portal 2 not found; pass -Game <folder>.'; exit 2 } }

# a port that nothing uses now, and a password of this run's own.
$listener = New-Object Net.Sockets.TcpListener([Net.IPAddress]::Loopback, 0)
$listener.Start()
$port = $listener.LocalEndpoint.Port
$listener.Stop()
$password = [guid]::NewGuid().ToString('N')

$data = Join-Path ([IO.Path]::GetTempPath()) ('p2sr-test-data-' + [guid]::NewGuid().ToString('N'))
$log = Join-Path $data 'logs/p2sr.log'
New-Item -ItemType Directory -Force -Path (Split-Path -Parent $log) | Out-Null
Initialize-TestConfig -UserData $data -FpsMax 60

# asks p2sr_status until it has the text, and returns what it said last.
function Wait-Status([string]$Pattern, [int]$TimeoutSeconds) {
    $deadline = (Get-Date).AddSeconds($TimeoutSeconds)
    do {
        Start-Sleep -Milliseconds 500
        $status = Invoke-Game @('p2sr_status') 120
    } until ($status -match $Pattern -or (Get-Date) -ge $deadline)
    return $status
}

$failed = $false
$running = $null
$process = $null
try {
    $arguments = @('-p2sr_data', $data, '-netconport', "$port", '-netconpassword', $password)
    $job = 'smoke-player-' + [guid]::NewGuid().ToString('N').Substring(0, 8)
    try {
        $running = Start-BackgroundGame -GameRoot $Game -Boot $boot -ArgumentList $arguments -Job $job -Environment @{ DXVK_LOG_PATH = Split-Path -Parent $log }
    } catch {
        Write-Host $_.Exception.Message
        Remove-Item -LiteralPath $data -Recurse -Force
        exit 2
    }
    # an object made while the game runs knows later whether it ended, and how.
    $process = Get-Process -Id $running.Root
    $null = $process.Handle
    Write-Host "started Portal 2 (pid $($running.Root)), on a desktop of its own and muted"

    Connect-Netcon -Port $port -Password $password -Running { -not $process.HasExited }
    $status = Wait-Status 'p2sr \S+: started' 120
    Test-Reading 'the client started' ($status -match 'p2sr (\S+): started') "$($Matches[1])"

    # a chamber, and its restart, which ends the first attempt.
    Invoke-Game @("p2sr_challenge_mode $chamber") 120 | Out-Null
    $status = Wait-Status "timer: running on $chamber" 180
    Test-Check "$chamber started" ($status -match "timer: running on $chamber") "$([regex]::Match($status, 'timer: .*'))"

    Invoke-Game @('p2sr_restart') 120 | Out-Null
    $restarted = "(?s)timer: running on $chamber.*session attempts: run 1 \(0 finished, 1 reset\)"
    $status = Wait-Status $restarted 120
    Test-Check 'it restarted' ($status -match $restarted) "$([regex]::Match($status, 'session attempts: .*'))"

    # a fix that this OS doesn't need says so there too.
    $issues = [regex]::Match($status, '(?s)issues:.*').Value -split '\r?\n' | Where-Object { $_ -match ' - ' -and $_ -notmatch ': not applicable here: ' }
    Test-Check 'the client has no issues' (-not $issues) "$issues"

    # the end, by itself. Stop-BackgroundGame would only end it.
    Send-Game @('quit')
    $ended = $process.WaitForExit(120000)
    Test-Check 'the game quit by itself' $ended 'it had to be ended after 120 s'
    if ($ended) { Test-Check 'it ended well' ($process.ExitCode -eq 0) "exit code $($process.ExitCode)" }
} catch {
    $code = if ($process -and $process.HasExited) { ", exit code $($process.ExitCode)" }
    Test-Check 'the run went to its end' $false "$($_.Exception.Message)$code"
} finally {
    Disconnect-Netcon
    if ($running) {
        $intrusion = Get-BackgroundGameIntrusion $running
        if ($intrusion) { Test-Check 'the game stayed hidden' $false $intrusion }
        Stop-BackgroundGame $running
    }
}

$last = Get-Content -LiteralPath $log -Tail 1 -ErrorAction SilentlyContinue
Test-Check 'everything is saved' ($last -match 'client stopped: everything is saved$') "the log ends with ""$last"""

if ($failed -or $KeepData) { Write-Host "user data kept in $data" } else { Remove-Item -LiteralPath $data -Recurse -Force -ErrorAction Continue }
if ($failed) { Write-Host 'FAIL'; exit 1 }
Write-Host 'PASS'
exit 0

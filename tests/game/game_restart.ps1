#!/usr/bin/env pwsh
# The one-click restarts (#1019), hidden, in three starts of the game that
# share one user data folder and one test profile:
#   1. a default start: no instant savestate hook, tier0's allocator table
#      unpatched (p2sr_status), a savestate only says what it needs; then
#      Restart with instant savestates on sp_a1_intro3 in Practice mode;
#   2. the start p2sr.exe makes once the first has closed: back on
#      sp_a1_intro3 in Practice mode with instant savestates, the badge not
#      legal, a savestate saves and loads; then Restart for runs;
#   3. back on sp_a1_intro3 in Run mode without them, unpatched again.
# Each start runs the script the last one named (p2sr_test_restart). Windows
# only for now (the relaunch is, #1019): the starts stay on a desktop of their
# own (-OwnDesktop), which the p2sr.exe a restart starts inherits. Exit code 0
# when every check holds, 2 when it can't run.
#
#   powershell -File tests/game/game_restart.ps1
param(
    [string]$Build = '',
    [string]$Game = '',
    [int]$TimeoutSeconds = 600,
    [switch]$KeepData
)

$ErrorActionPreference = 'Stop'
$onWindows = ($PSVersionTable.PSEdition -eq 'Desktop') -or $IsWindows
if (-not $onWindows) { Write-Host 'the restart is Windows only for now'; exit 2 }
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
. (Join-Path $repo 'scripts/lib/game_process.ps1')

if (-not $Build) { $Build = Join-Path $repo 'build/vs2022-x86/Release' }
$boot = (Resolve-Path -LiteralPath (Join-Path $Build 'p2sr.exe')).Path
if (-not $Game) { try { $Game = Find-GameRoot } catch { Write-Error 'Portal 2 not found; pass -Game <folder>.'; exit 2 } }

$data = Join-Path ([IO.Path]::GetTempPath()) ('p2sr-test-data-' + [guid]::NewGuid().ToString('N'))
$logs = Join-Path $data 'logs'
New-Item -ItemType Directory -Force -Path $logs | Out-Null
Initialize-TestConfig -UserData $data -FpsMax 60
$scripts = @{}
foreach ($name in 'default', 'instant', 'runs') { $scripts[$name] = Join-Path $data "$name.cfg" }

$map = 'sp_a1_intro3'
$common = @('p2sr_wait 30', 'p2sr_status')
$default = $common + @('p2sr_mode practice', "map $map", 'p2sr_wait_event level_start 180', "p2sr_expect_state map $map", 'p2sr_wait 60',
    'p2sr_savestate save 1', 'p2sr_wait 10', "p2sr_test_restart instant ""$($scripts.instant)""", 'p2sr_wait_seconds 60', 'p2sr_fail the game did not restart')
# the resume file starts the map half a second after the main menu shows.
$instant = @('p2sr_wait_event level_start 240', "p2sr_expect_state map $map", 'p2sr_wait 60', 'p2sr_status',
    'p2sr_savestate save 1', 'p2sr_wait 30', 'p2sr_savestate load 1', 'p2sr_wait 30',
    "p2sr_test_restart runs ""$($scripts.runs)""", 'p2sr_wait_seconds 60', 'p2sr_fail the game did not restart')
$runs = @('p2sr_wait_event level_start 240', "p2sr_expect_state map $map", 'p2sr_wait 60', 'p2sr_status', 'p2sr_pass')
Set-Content -LiteralPath $scripts.default -Value ($default -join "`n") -Encoding ASCII
Set-Content -LiteralPath $scripts.instant -Value ($instant -join "`n") -Encoding ASCII
Set-Content -LiteralPath $scripts.runs -Value ($runs -join "`n") -Encoding ASCII

# every p2sr.exe of this build: the restarts' too. The build is this
# checkout's own, so none of them is the player's.
function Get-BuildProcesses {
    @(Get-CimInstance Win32_Process -Filter "Name = 'p2sr.exe'" | Where-Object { $_.ExecutablePath -eq $boot } | ForEach-Object { [int]$_.ProcessId })
}
if ((Get-BuildProcesses).Count) { Write-Host "a p2sr.exe of $Build runs already"; exit 2 }

$job = 'game-restart-' + [guid]::NewGuid().ToString('N').Substring(0, 8)
$started = $null
$result = $null
$seen = @{}
$failures = 0
try {
    $started = Start-BackgroundGame -GameRoot $Game -Boot $boot -ArgumentList @('-p2sr_data', $data, '-p2sr_test', $scripts.default) -Job $job -OwnDesktop
    Write-Host "started Portal 2 (pid $($started.Root)), hidden on a desktop of its own"
    # each restart line, timed as it first shows in either log.
    $marks = @('restart: p2sr.exe \(process \d+\) starts the game again with', 'restart: resumed .* instant savestates on',
        'restart: p2sr.exe \(process \d+\) starts the game again without', 'restart: resumed .* instant savestates off')
    $deadline = (Get-Date).AddSeconds($TimeoutSeconds)
    $test = Join-Path $logs 'test.log'
    while ((Get-Date) -lt $deadline) {
        foreach ($name in 'p2sr.previous.log', 'p2sr.log') {
            $path = Join-Path $logs $name
            if (-not (Test-Path -LiteralPath $path)) { continue }
            $text = Get-Content -LiteralPath $path -Raw -ErrorAction SilentlyContinue
            foreach ($mark in $marks) { if (-not $seen.ContainsKey($mark) -and $text -match $mark) { $seen[$mark] = Get-Date } }
        }
        if (Test-Path -LiteralPath $test) {
            $final = Get-Content -LiteralPath $test | Where-Object { $_ -match '\[p2sr\] test (PASS|FAIL)' } | Select-Object -Last 1
            if ($final) { $result = $final; break }
        }
        if ($seen.Count -ge 1 -and -not (Get-BuildProcesses).Count) { Start-Sleep -Seconds 5; if (-not (Get-BuildProcesses).Count) { break } }
        Start-Sleep -Milliseconds 250
    }
} finally {
    $console = if ($started) { Join-Path $started.Profile 'console.log' } else { '' }
    $lines = if ($console -and (Test-Path -LiteralPath $console)) { @(Get-Content -LiteralPath $console -Encoding UTF8) } else { @() }
    if ($KeepData -and $lines.Count) { Set-Content -LiteralPath (Join-Path $logs 'console.log') -Value $lines -Encoding UTF8 }
    # the restarts' processes first, then the first one with its profile and desktop.
    foreach ($id in Get-BuildProcesses) { if (-not $started -or $id -ne $started.Root) { Stop-Process -Id $id -Force -ErrorAction SilentlyContinue } }
    if ($started) { Stop-BackgroundGame $started }
}

function Test-Line([string]$pattern, [string]$what) {
    $hit = $lines | Where-Object { $_ -match $pattern } | Select-Object -First 1
    if ($hit) { Write-Host "ok: $what ($($hit.Trim()))" } else { Write-Host "FAIL: $what"; $script:failures++ }
}
Write-Host "result: $result"
if ($result -notmatch '\[p2sr\] test PASS') { $failures++ }
Test-Line 'instant savestates: off this start \(not chosen\): none of their hooks is installed; tier0''s allocator table: (\d+) of \1 slots are tier0''s own \(unpatched\)' 'the default start has no hook and an unpatched allocator'
Test-Line 'savestates need Instant savestates' 'a savestate in the default start says what it needs'
Test-Line 'instant savestates: on this start, never legal' 'the second start has instant savestates'
Test-Line '- Instant savestates: the game started' 'the second start is not legal'
Test-Line 'savestate 1 loaded in' 'a savestate loads in the second start'
$off = @($lines | Where-Object { $_ -match 'instant savestates: off this start \(not chosen\): none of their hooks is installed; .*\(unpatched\)' }).Count
if ($off -ge 2) { Write-Host 'ok: the third start is without them again' } else { Write-Host "FAIL: the third start is without them again ($off default status lines)"; $failures++ }
$withTime = if ($seen.Count -eq $marks.Count) { ($seen[$marks[1]] - $seen[$marks[0]]).TotalSeconds } else { -1 }
$withoutTime = if ($seen.Count -eq $marks.Count) { ($seen[$marks[3]] - $seen[$marks[2]]).TotalSeconds } else { -1 }
foreach ($mark in $marks) { if (-not $seen.ContainsKey($mark)) { Write-Host "FAIL: no '$mark' in p2sr.log"; $failures++ } }
Write-Host ('restart with instant savestates: {0:0.0} s from the click to the map; for runs: {1:0.0} s' -f $withTime, $withoutTime)
if ($KeepData) { Write-Host "user data kept in $data" } else { Remove-Item -LiteralPath $data -Recurse -Force -ErrorAction SilentlyContinue }
if ($failures) { Write-Host "FAIL ($failures)"; exit 1 }
Write-Host 'PASS'
exit 0

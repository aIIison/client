#!/usr/bin/env pwsh
# A demo's timing matches the game: runs
# tests/game/demo_pause_records.cfg through scripts/game_test.ps1 with its own
# throwaway user data, then reads the run's two demos with demo_validator
# --report: the pause on sp_a1_intro1 is untimed, the two on sp_a1_wakeup are
# timed with the ticks the timer's log line says it counted on Wakeup, each says
# what paused the game and how many idle ticks the server had, and the clamped
# frames of a stretch above 1000 fps add up to the ticks the game went on. Exit
# code 0 when every check passed.
#
#   pwsh tests/game/demo_pause_records.ps1
param(
    [string]$Build = '',
    [string]$Game = ''
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
. (Join-Path $repo 'scripts/lib/build_folder.ps1')
. (Join-Path $repo 'scripts/lib/test_checks.ps1')
if (-not $Build) { $Build = Get-BuildFolder }

$arguments = @{ Script = (Join-Path $PSScriptRoot 'demo_pause_records.cfg'); KeepData = $true; Build = $Build }
if ($Game) { $arguments.Game = $Game }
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
$data = $kept.Groups[1].Value.Trim()
$lines = Get-Content -LiteralPath (Join-Path $data 'logs/console.log') -Encoding UTF8

$failed = $false

$timed = $lines |
    ForEach-Object { [regex]::Match($_, '(\d+) paused ticks on sp_a1_wakeup are timed') } |
    Where-Object Success |
    Select-Object -Last 1
$timerTicks = if ($timed) { [int]$timed.Groups[1].Value } else { -1 }
Test-Reading 'the timer counted the Wakeup pauses' ($timerTicks -gt 60 -and $timerTicks -lt 120) "$timerTicks ticks"

$validator = Join-Path $Build $(if ($IsLinux) { 'demo_validator' } else { 'demo_validator.exe' })
$folder = @(Get-ChildItem -LiteralPath (Join-Path $data 'demos/fullgame/sp') -Directory -ErrorAction SilentlyContinue) |
    Select-Object -First 1
$demos = if ($folder) { $folder.FullName } else { $data }
$first = Get-DemoReport $validator (Join-Path $demos '01_sp_a1_intro1.dem')
$second = Get-DemoReport $validator (Join-Path $demos '02_sp_a1_wakeup.dem')
$firstPauses = @($first | Where-Object { $_ -match 'pause \d+ ticks paused' })
$secondPauses = @($second | Where-Object { $_ -match 'pause \d+ ticks paused' })
Test-Reading 'both demos pass' (
    $first[0] -match ': PASS$' -and $second[0] -match ': PASS$'
) "$($first[0]) | $($second[0])"
Test-Reading 'the ordinary pause is untimed' (
    $firstPauses.Count -eq 1 -and $firstPauses[0] -match 'untimed$'
) (
    $firstPauses -join ' | '
)
$counted = (Get-Matches $secondPauses 'timed: (\d+) ticks counted$' | Measure-Object -Sum).Sum
Test-Reading 'the Wakeup pauses are timed with the timer''s ticks' (
    $secondPauses.Count -eq 2 -and $counted -eq $timerTicks
) ($secondPauses -join ' | ')
Test-Reading 'the report''s sum is the timer''s' (
    @($second | Where-Object { $_ -match "pauses: 2, 2 timed, $timerTicks ticks the timer counted" }).Count -eq 1
) 'pauses line'

# what each clock made of them.
$ordinary = @($first | Where-Object { $_ -match 'pause measured ' })
$wakeup = @($second | Where-Object { $_ -match 'pause measured ' })
$parts = $ordinary + $wakeup
Test-Reading 'only Wakeup credits a pause' (
    $ordinary.Count -eq 1 -and $ordinary[0] -match "doesn't count pauses here, 0 ticks credited" -and
    $wakeup.Count -eq 2 -and @($wakeup -match 'timer counts pauses here, [1-9]').Count -eq 2
) ($parts -join ' | ')
Test-Reading 'each pause says what it came from' (
    $parts.Count -eq 3 -and $parts[1] -match 'by the console, single player' -and
    $parts[2] -match 'by the pause menu, single player'
) 'console, menu'
Test-Reading 'the paused server had idle ticks' (
    @($parts -match ', [1-9]\d* idle server ticks').Count -eq 3
) ((Get-Matches $parts '(\d+ idle server ticks)') -join ', ')

# how the levels came in, and at what speed they ran.
$timing = @($second | Where-Object { $_ -match 'first frame |frame setup |speed ' })
$timing | ForEach-Object { Write-Host "    $_" }
Test-Reading 'the level''s first played frame is there' (@($timing -match 'first frame at tick').Count -eq 1) 'one'
Test-Reading 'the lifted cap is put back' (
    @($timing -match 'frame setup fps_max 0 lifted for a load').Count -le 1 -and
    @($timing -match 'frame setup fps_max \d+, 1 ms floor off').Count -ge 1
) 'frame setups'
Test-Reading 'the fast stretch is found' (@($timing -match 'speed [2-9]\.|speed 1\.[1-9]').Count -ge 1) 'speed'

# with the floor in, every frame under 1 ms counts as one, and the game goes on by just that much.
$clamped = @($second | Where-Object { $_ -match 'clamped frame .*\(floor\)$' })
$ticks = @(Get-Matches $clamped 'at tick (\d+)' | ForEach-Object { [int]$_ })
$went = if ($ticks.Count) { ($ticks[-1] - $ticks[0]) * 1000 / 60 } else { 0 }
Test-Reading 'the clamped frames add up to the game''s time' (
    $clamped.Count -gt 3000 -and [math]::Abs($went / $clamped.Count - 1) -lt 0.1
) "$($clamped.Count) frames of 1 ms, $([math]::Round($went)) ms of ticks"

Remove-Item -LiteralPath $data -Recurse -Force -ErrorAction Continue
if ($failed) { exit 1 }
Write-Host 'PASS'

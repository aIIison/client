#!/usr/bin/env pwsh
# Savestates saved and loaded over and over: on each map, in practice
# mode, savestate 1 and 2 are saved and loaded in turn for -Rounds rounds
# (a load of the other slot is a whole restore, of the same slot one of the
# pages written since), in a game started with instant savestates. Writes
# the test script to a temporary file, runs it through scripts/game_test.ps1
# and checks console.log: every save and load done, and the game still
# running at the end. Exit code 0 on PASS.
# With -LevelStart, in challenge mode: savestate 1 is saved on the level's first
# frame, about 3 s before an arrival elevator's door opens, and loaded -Rounds
# times, each load a while after the last, as a player who restarts does.
#
#   pwsh tests/game/savestate_loop.ps1
#   pwsh tests/game/savestate_loop.ps1 -LevelStart
param(
    [string[]]$Maps = @('sp_a1_intro3', 'sp_a2_laser_intro', 'sp_a3_jump_intro'),
    # each round is one save and one load.
    [int]$Rounds = 50,
    [switch]$LevelStart,
    [string]$Build = '',
    [string]$Game = '',
    [switch]$KeepData
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)

# a load takes a few frames.
$afterSave = 'p2sr_wait 10'
$afterLoad = 'p2sr_wait 10'

$lines = @('p2sr_wait 30', 'p2sr_mode practice')
foreach ($map in $Maps) {
    if ($LevelStart) {
        $lines += "echo SAVESTATES $map", "p2sr_practice_start $map cm", 'p2sr_wait_event level_start 180', 'p2sr_savestate save 1', $afterSave
        for ($load = 0; $load -lt $Rounds; ++$load) { $lines += 'p2sr_wait 40', 'p2sr_savestate load 1', $afterLoad }
        continue
    }

    $lines += "map $map", 'p2sr_wait_event level_start 180', "p2sr_expect_state map $map", 'p2sr_wait 60'
    # one pass is two rounds: save 1, save 2, load 1 (whole), load 2 (whole).
    for ($pass = 0; $pass -lt [math]::Ceiling($Rounds / 2); ++$pass) {
        $lines += 'p2sr_savestate save 1', $afterSave, 'p2sr_savestate save 2', $afterSave
        $lines += 'p2sr_savestate load 1', $afterLoad, 'p2sr_savestate load 2', $afterLoad
    }
    $lines += 'p2sr_status'
}
$lines += 'p2sr_pass'

$script = Join-Path ([IO.Path]::GetTempPath()) ('p2sr-savestate-loop-' + [guid]::NewGuid().ToString('N') + '.cfg')
$data = Join-Path ([IO.Path]::GetTempPath()) ('p2sr-test-data-' + [guid]::NewGuid().ToString('N'))
Set-Content -LiteralPath $script -Value ($lines -join "`n") -Encoding ASCII
New-Item -ItemType Directory -Force -Path $data | Out-Null
try {
    $arguments = @{ Script = $script; DataFolder = $data; TimeoutSeconds = 420; InstantSavestates = $true }
    if ($Build) { $arguments.Build = $Build }
    if ($Game) { $arguments.Game = $Game }
    & (Join-Path $repo 'scripts/game_test.ps1') @arguments
    $testExit = $LASTEXITCODE

    $console = Join-Path $data 'logs/console.log'
    $log = if (Test-Path -LiteralPath $console) { Get-Content -LiteralPath $console -Encoding UTF8 } else { @() }
    $passes = [math]::Ceiling($Rounds / 2) * $Maps.Count
    $saves = if ($LevelStart) { $Maps.Count } else { 2 * $passes }
    $loads = if ($LevelStart) { $Rounds * $Maps.Count } else { 2 * $passes }
    $saved = @($log | Where-Object { $_ -match '\[p2sr\] savestate \d saved' }).Count
    $loaded = @($log | Where-Object { $_ -match '\[p2sr\] savestate \d loaded' }).Count
    $refused = @($log | Where-Object { $_ -match "\[p2sr\] savestate.*(couldn't|being saved or loaded|isn't saved)" })
    Write-Host "saves: $saved of $saves, loads: $loaded of $loads"
    $refused | Select-Object -First 5 | ForEach-Object { Write-Host "refused: $_" }
    $ok = $testExit -eq 0 -and $saved -eq $saves -and $loaded -eq $loads -and $refused.Count -eq 0
    if ($ok) { Write-Host 'PASS' } else { Write-Host 'FAIL' }
} finally {
    Remove-Item -LiteralPath $script -Force -ErrorAction SilentlyContinue
    if ($KeepData) {
        Write-Host "user data kept in $data"
    } else {
        Remove-Item -LiteralPath $data -Recurse -Force -ErrorAction Continue
    }
}
if ($ok) { exit 0 } else { exit 1 }

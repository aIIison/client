#!/usr/bin/env pwsh
# cm_cheat_mark: runs tests/game/cm_cheat_mark.cfg through
# scripts/game_test.ps1 and checks its console.log, step by step: the
# session's cheat mark, whether the client cleared it, and whether the
# level's end sent a result (which the leaderboard guard keeps from the boards,
# as every test run's). Exit code 0 when every check holds.
#
#   pwsh tests/game/cm_cheat_mark.ps1
param(
    [string]$Build = '',
    [string]$Game = ''
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$folder = Join-Path (
    [IO.Path]::GetTempPath()
) (
    "p2sr-test-cm-cheat-mark-" + [guid]::NewGuid().ToString('N').Substring(0, 8)
)

# the client's detail lines, on through every restart (+p2sr_setting_on lets go at one).
. (Join-Path $repo 'scripts/lib/test_settings.ps1')
New-Item -ItemType Directory -Force -Path $folder | Out-Null
Write-TestSettings $folder @('console_details = 1')
$arguments = @{ Script = (Join-Path $PSScriptRoot 'cm_cheat_mark.cfg'); DataFolder = $folder; TimeoutSeconds = 420 }
if ($Build) { $arguments.Build = $Build }
if ($Game) { $arguments.Game = $Game }
& (Join-Path $repo 'scripts/game_test.ps1') @arguments | Out-Null
$passed = $LASTEXITCODE -eq 0

$console = Join-Path $folder 'logs/console.log'
$lines = if (Test-Path -LiteralPath $console) { @(Get-Content -LiteralPath $console -Encoding UTF8) } else { @() }
$told = '^p2sr_step \w+|cheat mark|^"sv_cheats"|leaderboard guard: (kept|the game uploads)|ChallengeModeCheatSession'
$lines | Where-Object { $_ -match $told } | ForEach-Object { Write-Host $_ }

# what follows each "p2sr_step <name>" line, up to the next one. the clear
# happens at the level start, before the step's own line.
$steps = @{}
$name = 'start'
foreach ($line in $lines) {
    if ($line -match '^p2sr_step (\w+)') { $name = $Matches[1] }
    if (-not $steps.ContainsKey($name)) { $steps[$name] = @() }
    $steps[$name] += $line
}

function Get-Count([string]$Step, [string]$Pattern) { @($steps[$Step] | Where-Object { $_ -match $Pattern }).Count }
function Test-Mark([string]$Step, [string]$Mark) { (Get-Count $Step "cheat mark $Mark,") -ge 1 }
$kept = 'leaderboard guard: kept the finish from the boards \(test runs never go to the boards\)'
$dropped = 'kept the stock popup closed \(ChallengeModeCheatSession\)'
$cleared = "the session's cheat mark is cleared"

# what the marks and the leaderboard guard must say.
$checks = @(
    @{ Name = 'the game test passed'; Ok = $passed },
    @{
        Name = 'without Practice: no mark, one result'
        Ok = (Test-Mark 'clean' 'no') -and (Get-Count 'clean' $kept) -eq 1
    },
    @{ Name = 'Practice marks the session'; Ok = Test-Mark 'practice' 'yes' },
    @{
        Name = 'Run leaves the mark, the restart clears it'
        Ok = (Test-Mark 'run' 'yes') -and (Get-Count 'run' $cleared) -eq 1
    },
    @{
        Name = 'the new attempt: no mark, one result'
        Ok = (
            Test-Mark 'restarted' 'no'
        ) -and (
            Get-Count 'restarted' $kept
        ) -eq 1 -and (
            Get-Count 'restarted' $dropped
        ) -eq 0
    },
    @{
        Name = 'sv_cheats on at the restart: not cleared'
        Ok = (Get-Count 'restarted' $cleared) -eq 0 -and (Test-Mark 'cheats_on' 'yes')
    },
    @{
        Name = 'and its end sent no result'
        Ok = (Get-Count 'cheats_on' $kept) -eq 0 -and (Get-Count 'cheats_on' $dropped) -eq 1
    },
    @{
        Name = "the game's own restart clears it"
        Ok = (Get-Count 'cheats_on' $cleared) -ge 1 -and (Test-Mark 'stock_restart' 'no')
    },
    @{
        Name = 'a chamber started from a marked one: no mark, one result'
        Ok = (Test-Mark 'before_start' 'yes') -and (Test-Mark 'started' 'no') -and (Get-Count 'started' $kept) -eq 1
    },
    @{
        Name = 'every clear worked'
        Ok = @($lines | Where-Object { $_ -match "cheat mark couldn't be cleared" }).Count -eq 0
    },
    @{
        Name = 'nothing was uploaded'
        Ok = @(
            $lines |
                Where-Object {
                    $_ -match 'leaderboard guard: the game uploads the finish|PlayerLocal::UpdateLeaderboardData for'
                }
        ).Count -eq 0
    }
)

$failures = 0
foreach ($check in $checks) {
    Write-Host "$(if ($check.Ok) { 'ok  ' } else { 'FAIL' }) $($check.Name)"
    if (-not $check.Ok) { $failures++ }
}

if ($failures) { Write-Host "logs in $folder"; exit 1 }
Remove-Item -LiteralPath $folder -Recurse -Force -ErrorAction Continue
Write-Host 'PASS'
exit 0

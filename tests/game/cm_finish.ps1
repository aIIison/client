#!/usr/bin/env pwsh
# A finished challenge mode attempt never reaches the boards from a test run
# and is saved only when it's legal (#326). Runs tests/game/cm_finish.cfg
# through scripts/game_test.ps1 with its own throwaway user data, then checks
# the run's console.log and that the player's own run history didn't change.
# Exit code 0 when every check passed.
#
#   pwsh tests/game/cm_finish.ps1
param(
    [string]$Build = '',
    [string]$Game = ''
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)

# the player's own run history, which a test must never write: its files
# before and after the run.
$appData = if ($env:APPDATA) { $env:APPDATA } elseif ($env:XDG_DATA_HOME) { $env:XDG_DATA_HOME } else { Join-Path $HOME '.local/share' }
$realStore = Join-Path $appData 'P2SR Client'
function Get-StoreHash {
    if (-not (Test-Path -LiteralPath $realStore)) { return '' }
    $files = Get-ChildItem -LiteralPath $realStore -File -Filter 'history.db*' | Where-Object { $_.Name -ne 'history.db-shm' } | Sort-Object Name
    ($files | ForEach-Object { $_.Name + ':' + (Get-FileHash -LiteralPath $_.FullName -Algorithm SHA256).Hash }) -join ';'
}
$storeBefore = Get-StoreHash

$arguments = @{ Script = (Join-Path $PSScriptRoot 'cm_finish.cfg'); KeepData = $true; TimeoutSeconds = 420 }
if ($Build) { $arguments.Build = $Build }
if ($Game) { $arguments.Game = $Game }
$output = & (Join-Path $repo 'scripts/game_test.ps1') @arguments 6>&1 | ForEach-Object { "$_" }
$output | ForEach-Object { Write-Host $_ }
if ($LASTEXITCODE -ne 0) {
    Write-Host 'FAIL: the game test itself failed'
    exit 1
}

$kept = $output | ForEach-Object { [regex]::Match($_, 'user data kept in (.+)$') } | Where-Object Success | Select-Object -Last 1
$console = Join-Path $kept.Groups[1].Value.Trim() 'logs/console.log'
if (-not (Test-Path -LiteralPath $console)) {
    Write-Host "FAIL: no console.log at $console"
    exit 1
}
$lines = Get-Content -LiteralPath $console -Encoding UTF8

$failed = $false
function Test-Check([string]$name, [bool]$ok, [string]$detail) {
    if ($ok) { Write-Host "ok: $name" } else { Write-Host "FAIL: $name ($detail)"; $script:failed = $true }
}

$uploads = @($lines | Where-Object { $_ -match 'PlayerLocal::UpdateLeaderboardData for' })
Test-Check 'the game never uploaded a finish' ($uploads.Count -eq 0) "$($uploads.Count) upload lines"
$guarded = @($lines | Where-Object { $_ -match 'leaderboard guard: kept the finish from the boards \(test runs never go to the boards\)' })
Test-Check 'the guard kept every finish from the boards' ($guarded.Count -ge 3) "$($guarded.Count) kept"
$through = @($lines | Where-Object { $_ -match 'leaderboard guard: the game uploads the finish' })
Test-Check 'the guard let nothing through' ($through.Count -eq 0) "$($through.Count) let through"
$popups = @($lines | Where-Object { $_ -match 'hide_cm_popup: kept the stock popup closed \(leaderboard_open 1\)' })
Test-Check 'the stock scoreboard stayed closed' ($popups.Count -ge 3) "$($popups.Count) kept closed"

$finished = @($lines | Where-Object { $_ -match 'run finished: ' })
Test-Check 'the panel opened for every finish' ($finished.Count -ge 3) "$($finished.Count) finishes"
if ($finished.Count -ge 3) {
    Test-Check 'the default rows make the first finish unsaved' ($finished[0] -match "Not saved . performance fixes aren't verified yet") $finished[0]
    Test-Check 'the legal finishes are saved' (($finished[1] -match ', Saved;') -and ($finished[2] -match ', Saved;')) ($finished[1] + ' | ' + $finished[2])
    Test-Check 'no finish went to the boards' (@($finished | Where-Object { $_ -match 'A test run: not submitted to the boards' }).Count -eq $finished.Count) ($finished -join ' | ')
}

# the panel's Restart, Next chamber and Back to chamber list took clicks; the
# next chamber had the game's own session; the browser was up at the menu.
$clicked = @($lines | Where-Object { $_ -match 'ui probe +clicked select\([012]\)' })
Test-Check 'Restart, Next chamber and Back to chamber list took clicks' ($clicked.Count -ge 3) "$($clicked.Count) clicks"
$sessionless = @($lines | Where-Object { $_ -match 'NO GAME SESSION' })
Test-Check 'every chamber had the game''s challenge mode session' ($sessionless.Count -eq 0) "$($sessionless.Count) loads without one"
$browser = @($lines | Where-Object { $_ -match 'ui probe +challenge_mode isn''t open' })
Test-Check 'Back to chamber list opened the browser' ($browser.Count -eq 0) 'the browser wasn''t open'

$storeAfter = Get-StoreHash
Test-Check "the player's run history is unchanged" ($storeBefore -eq $storeAfter) 'history.db changed during the run'

if ($failed) { exit 1 }
Write-Host 'PASS'
exit 0

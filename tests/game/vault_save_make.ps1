#!/usr/bin/env pwsh
# Make one for the Vault save (#398). Runs tests/game/vault_save_make.cfg
# through scripts/game_test.ps1 with its own throwaway user data and checks:
# - the Fullgame screen started making it and the game saved p2sr_vault;
# - p2sr_vault.sav is in that user data's saves folder, and no file of it
#   appeared in the test profile's SAVE folder;
# - the install's SAVE folder is the same before and after: every file's
#   name, size and time (listed only, never opened, so the player's saves
#   are neither read nor changed);
# - Play loaded it, and the run's time started at 18980 ticks on the
#   power-up input.
# Exit code 0 when every check passed.
#
#   pwsh tests/game/vault_save_make.ps1
param(
    [string]$Build = '',
    [string]$Game = ''
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
. (Join-Path $repo 'scripts/lib/game_process.ps1')
. (Join-Path $repo 'scripts/lib/save_folders.ps1')
if (-not $Game) { $Game = Find-GameRoot }

$installBefore = Get-InstallSaveListing $Game
$watcher = Start-ProfileSaveWatcher
try {
    $arguments = @{ Script = (Join-Path $PSScriptRoot 'vault_save_make.cfg'); KeepData = $true; TimeoutSeconds = 420; Game = $Game }
    if ($Build) { $arguments.Build = $Build }
    $output = & (Join-Path $repo 'scripts/game_test.ps1') @arguments 6>&1 | ForEach-Object { "$_" }
    $testExit = $LASTEXITCODE
} finally {
    $profileFiles = Stop-ProfileSaveWatcher $watcher
}
$output | ForEach-Object { Write-Host $_ }
Write-Host "files seen in the test profile's SAVE folder: $($profileFiles -join ', ')"
if ($testExit -ne 0) {
    Write-Host 'FAIL: the game test itself failed'
    exit 1
}

$kept = $output | ForEach-Object { [regex]::Match($_, 'user data kept in (.+)$') } | Where-Object Success | Select-Object -Last 1
$data = $kept.Groups[1].Value.Trim()
$console = Join-Path $data 'logs/console.log'
if (-not (Test-Path -LiteralPath $console)) {
    Write-Host "FAIL: no console.log at $console"
    exit 1
}
$lines = Get-Content -LiteralPath $console -Encoding UTF8

$failed = $false
function Test-Check([string]$name, [bool]$ok, [string]$detail) {
    if ($ok) { Write-Host "ok: $name" } else { Write-Host "FAIL: $name ($detail)"; $script:failed = $true }
}

Test-Check 'Make one started' (@($lines | Where-Object { $_ -match 'fullgame screen: making vault' }).Count -gt 0) 'no "making vault" line'
$saves = Join-Path $data 'saves'
$stored = @()
if (Test-Path -LiteralPath $saves) { $stored = @(Get-ChildItem -LiteralPath $saves -File | ForEach-Object Name) }
Write-Host "files in the user data's saves folder: $($stored -join ', ')"
Test-Check 'the Vault save is in the user data' ($stored -contains 'p2sr_vault.sav') ($stored -join ', ')
$leaked = @($profileFiles | Where-Object { $_ -like 'p2sr_vault*' })
Test-Check "no Vault save file in the test profile's SAVE folder" ($leaked.Count -eq 0) ($leaked -join ', ')
Test-Check "the install's SAVE folder is unchanged" ($installBefore -eq (Get-InstallSaveListing $Game)) 'a file in it was added, removed or changed'
Test-Check 'Play loaded the Vault save' (@($lines | Where-Object { $_ -match 'Loading game from .*p2sr_vault\.sav' }).Count -gt 0) 'no "Loading game from" line'
$failures = @($lines | Where-Object { $_ -match 'Save failed|REJECTING|invalid file name|Error loading|(Unable to|Couldn''t) .*(p2sr_vault|\.sav|\.hl\d)' })
Test-Check 'no save or load errors' ($failures.Count -eq 0) ($failures -join ' | ')

# the run started on the power-up with the Vault save's time: the status
# right after the timer's start shows it running at 18980 ticks, give or
# take the ticks between the input and the status line.
$statuses = @($lines | Where-Object { $_ -match 'fullgame: .*start Vault save' })
$idle = $statuses.Count -ge 2 -and $statuses[-2] -match ', idle, '
$status = [regex]::Match($(if ($statuses.Count) { $statuses[-1] } else { '' }), ', running, \S+ \((\d+) ticks\)')
$ticks = if ($status.Success) { [int]$status.Groups[1].Value } else { -1 }
Write-Host "the run's time at the status line: $ticks ticks"
Test-Check 'no run before the power-up' $idle ($statuses -join ' | ')
Test-Check 'the run started at 18980 ticks on the power-up' ($ticks -ge 18980 -and $ticks -le 18990) "$ticks ticks"

if ($failed) { exit 1 }
Write-Host 'PASS'
exit 0

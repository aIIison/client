#!/usr/bin/env pwsh
# The Vault save keeps its files in the client's own folder, never in a game
# folder. Runs tests/game/vault_save_redirect.cfg through
# scripts/game_test.ps1 with its own throwaway user data and checks:
# - p2sr_vault.sav is in the build's saves folder, which is removed afterwards;
# - none of its files appeared in the test profile's SAVE folder;
# - the install's SAVE folder is the same before and after (only listed);
# - the game saved and loaded it in run mode, with savestates off.
# Exit code 0 when every check passed.
#
#   pwsh tests/game/vault_save_redirect.ps1
param(
    [string]$Build = '',
    [string]$Game = ''
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
. (Join-Path $repo 'scripts/lib/game_process.ps1')
. (Join-Path $repo 'scripts/lib/save_folders.ps1')
if (-not $Game) { $Game = Find-GameRoot }
if (-not $Build) {
    $onWindows = [Environment]::OSVersion.Platform -eq [PlatformID]::Win32NT
    $Build = if ($onWindows) { Join-Path $repo 'build/vs2022-x86/Release' } else { Join-Path $repo 'build/linux-x86' }
}

$installBefore = Get-InstallSaveListing $Game
$saves = New-BuildSaves $Build
$watcher = Start-ProfileSaveWatcher
try {
    $arguments = @{
        Script = (Join-Path $PSScriptRoot 'vault_save_redirect.cfg')
        KeepData = $true
        TimeoutSeconds = 420
        Game = $Game
        Build = $Build
    }
    $output = & (Join-Path $repo 'scripts/game_test.ps1') @arguments 6>&1 | ForEach-Object { "$_" }
    $testExit = $LASTEXITCODE
} finally {
    $profileFiles = Stop-ProfileSaveWatcher $watcher
    $stored = @(Get-ChildItem -LiteralPath $saves -File | ForEach-Object Name)
    Remove-BuildSaves $saves
}
$output | ForEach-Object { Write-Host $_ }
Write-Host "files seen in the test profile's SAVE folder: $($profileFiles -join ', ')"
if ($testExit -ne 0) {
    Write-Host 'FAIL: the game test itself failed'
    exit 1
}

$kept = $output |
    ForEach-Object { [regex]::Match($_, 'user data kept in (.+)$') } |
    Where-Object Success |
    Select-Object -Last 1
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

Write-Host "files in the build's saves folder: $($stored -join ', ')"
Test-Check "the Vault save is in the client's folder" ($stored -contains 'p2sr_vault.sav') ($stored -join ', ')
$leaked = @($profileFiles | Where-Object { $_ -like 'p2sr_vault*' })
Test-Check "no Vault save file in the test profile's SAVE folder" ($leaked.Count -eq 0) ($leaked -join ', ')
Test-Check "the install's SAVE folder is unchanged" (
    $installBefore -eq (Get-InstallSaveListing $Game)
) 'a file in it was added, removed or changed'
Test-Check 'the run saves are available' (
    @($lines | Where-Object { $_ -match 'run saves .*unavailable' }).Count -eq 0
) (
    ($lines | Where-Object { $_ -match 'run saves .*unavailable' }) -join ' | '
)
Test-Check 'the game loaded the Vault save' (
    @($lines | Where-Object { $_ -match 'Loading game from .*p2sr_vault\.sav' }).Count -gt 0
) 'no "Loading game from" line'
$failures = @(
    $lines |
        Where-Object {
            $_ -match 'Save failed|invalid file name|Error loading|(Unable to|Couldn''t) .*(p2sr_vault|\.sav|\.hl\d)'
        }
)
Test-Check 'no save or load errors' ($failures.Count -eq 0) ($failures -join ' | ')

if ($failed) { exit 1 }
Write-Host 'PASS'
exit 0

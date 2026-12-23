#!/usr/bin/env pwsh
# The Restart key out of challenge mode: runs fullgame_reset.cfg and
# fullgame_reset_vault.cfg and checks console.log. Exit code 0 when every check
# holds.
#
#   pwsh tests/game/fullgame_reset.ps1
param(
    [string]$Build = '',
    [string]$Game = ''
)

# What it checks:
# The Restart key out of challenge mode: runs tests/game/fullgame_reset.cfg
# (a Chapter 2 run reset on its second map) and tests/game/fullgame_reset_vault.cfg
# (the full game's Vault save start reloaded) through scripts/game_test.ps1, each
# with a user data folder of its own whose settings.ini picks the category, and
# checks console.log:
# - the chapter run was running before the key with its first split, and a
#   new run runs on sp_a2_laser_intro after it, with no splits (the old one
#   ended as a reset; p2sr_debug_events doesn't print the timer's events);
# - after the key the Vault save loaded ("p2sr_vault") and sp_a1_intro1 is the
#   map again.
# The Vault run makes its own p2sr_vault save in the build's saves/ (the client
# folder's, where the save redirect keeps run saves); a save that wasn't there
# before is removed afterwards. Exit code 0 when every check holds.

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
. (Join-Path $repo 'scripts/lib/test_settings.ps1')
$onWindows = [Environment]::OSVersion.Platform -eq [PlatformID]::Win32NT
if (-not $Build) {
    $Build = if ($onWindows) { Join-Path $repo 'build/vs2022-x86/Release' } else { Join-Path $repo 'build/linux-x86' }
}

# one run: its own user data with settings.ini, the console log's lines back.
function Invoke-ResetRun([string]$Script, [string]$Config) {
    $data = Join-Path ([IO.Path]::GetTempPath()) ('p2sr-test-data-reset-' + [guid]::NewGuid().ToString('N'))
    New-Item -ItemType Directory -Force -Path $data | Out-Null
    Write-TestSettings $data $Config
    $arguments = @{
        Script = (Join-Path $PSScriptRoot $Script); DataFolder = $data; TimeoutSeconds = 420; Build = $Build
    }
    if ($Game) { $arguments.Game = $Game }
    $output = & (Join-Path $repo 'scripts/game_test.ps1') @arguments 6>&1 | ForEach-Object { "$_" }
    $output | ForEach-Object { Write-Host $_ }
    $console = Join-Path $data 'logs/console.log'
    $lines = @()
    if (Test-Path -LiteralPath $console) {
        $lines = @(Get-Content -LiteralPath $console -Encoding UTF8 | ForEach-Object { $_.Trim() })
    }
    Remove-Item -Recurse -Force -LiteralPath $data -ErrorAction Continue
    return @{ Passed = (($output | Select-Object -Last 1) -eq 'PASS'); Lines = $lines }
}

# the lines between a marker and the next one.
function Get-After([string[]]$Lines, [string]$Marker) {
    $at = [array]::IndexOf($Lines, $Marker)
    if ($at -lt 0) { return @() }
    $end = $at + 1
    while ($end -lt $Lines.Count -and $Lines[$end] -notlike '`[reset`]*') { ++$end }
    return @($Lines[($at + 1)..([Math]::Max($at + 1, $end - 1))])
}

$checks = [ordered]@{}

$chapter = Invoke-ResetRun 'fullgame_reset.cfg' 'fullgame_category = "sp_ch2"'
$before = (Get-After $chapter.Lines '[reset] before') -join "`n"
$key = (Get-After $chapter.Lines '[reset] key') -join "`n"
$after = (Get-After $chapter.Lines '[reset] after') -join "`n"
$checks['chapter: the run was running on its second map, one split in'] = $before -match 'fullgame: Chapter 2: The Cold Boot \(sp_ch2\), running.*, 1 splits'
$checks['chapter: it runs again from sp_a2_laser_intro, no splits'] = $after -match 'fullgame: Chapter 2: The Cold Boot \(sp_ch2\), running.*, 0 splits'
$checks['chapter: the game test passed'] = $chapter.Passed

$saves = Join-Path $Build 'saves'
$vaultSave = Join-Path $saves 'p2sr_vault.sav'
$hadSaves = Test-Path -LiteralPath $saves
$hadVault = Test-Path -LiteralPath $vaultSave
New-Item -ItemType Directory -Force -Path $saves | Out-Null
try {
    $vault = Invoke-ResetRun 'fullgame_reset_vault.cfg' "fullgame_category = `"sp`"`nfullgame_start = `"vault`""
} finally {
    if (-not $hadVault) {
        Get-ChildItem -LiteralPath $saves -Filter 'p2sr_vault*' -ErrorAction SilentlyContinue | Remove-Item -Force
    }
    if (-not $hadSaves -and -not (Get-ChildItem -LiteralPath $saves -Force -ErrorAction SilentlyContinue)) {
        Remove-Item -LiteralPath $saves -Force
    }
}
$vaultKey = (Get-After $vault.Lines '[reset] key') -join "`n"
$checks['vault: the key loaded the Vault save'] = $vaultKey -match 'p2sr_vault'
$checks['vault: sp_a1_intro1 again'] = ($vault.Lines -join "`n") -match '\[reset\] after' -and $vault.Passed

$failed = $false
foreach ($check in $checks.GetEnumerator()) {
    Write-Host ('{0}: {1}' -f ($(if ($check.Value) { 'ok' } else { 'FAIL' })), $check.Key)
    $failed = $failed -or -not $check.Value
}
if ($failed) {
    Write-Host "chapter, before: $before"
    Write-Host "chapter, key: $key"
    Write-Host "chapter, after: $after"
    Write-Host "vault, key: $vaultKey"
    exit 1
}
exit 0

#!/usr/bin/env pwsh
# A chapter's run that began on a save says so in its demos, also in a later one, and a run on a new level says that. Runs
# tests/game/chapter_restore_origin.cfg through scripts/game_test.ps1 with chapter 3 picked. Exit code 0 when both do.
#
#   pwsh tests/game/chapter_restore_origin.ps1
param(
    [string]$Build = '',
    [string]$Game = ''
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
. (Join-Path $repo 'scripts/lib/test_settings.ps1')

$data = Join-Path ([IO.Path]::GetTempPath()) ('p2sr-restore-origin-' + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Force -Path $data | Out-Null
Write-TestSettings $data "feature_leaderboards = 0`nfullgame_category = `"sp_ch3`""

$arguments = @{ Script = (Join-Path $PSScriptRoot 'chapter_restore_origin.cfg'); DataFolder = $data; TimeoutSeconds = 420 }
if ($Build) { $arguments.Build = $Build }
if ($Game) { $arguments.Game = $Game }

try {
    & (Join-Path $repo 'scripts/game_test.ps1') @arguments
    if ($LASTEXITCODE -ne 0) { Write-Host 'FAIL: the game test itself failed'; exit 1 }
    $lines = @(Get-Content -LiteralPath (Join-Path $data 'logs/console.log') -Encoding UTF8)
} finally {
    Remove-Item -LiteralPath $data -Recurse -Force -ErrorAction Continue
}

# what each of the two demos has at its start.
$began = @($lines |
    ForEach-Object { [regex]::Match($_, 'tick 0: state autosplitter = .* start=new_game began=(\S+)') } |
    Where-Object Success |
    ForEach-Object { $_.Groups[1].Value })

Write-Host "the demos say: $($began -join ', ')"
if (($began -join ' ') -ne 'save new_level') { Write-Host 'FAIL: expected save, new_level'; exit 1 }
Write-Host 'PASS'

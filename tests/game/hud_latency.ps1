#!/usr/bin/env pwsh
# the Performance HUD's latency readouts (#1207): runs tests/game/hud_latency.cfg
# through scripts/game_test.ps1, installed with Newer DXVK on (so the client's
# Vulkan layer runs even in a game started as administrator, #1201) and the
# readouts on in every layout. tests/game/timescale.ps1 then checks the
# stretch with them on keeps game time with wall time, and the HUD's numbers
# are printed next to p2sr_trace's summary and p2sr_latency_timings' medians
# for the same frames.
#
#   pwsh tests/game/hud_latency.ps1
param(
    [string]$Build = '',
    [string]$Game = ''
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$folder = Join-Path ([IO.Path]::GetTempPath()) ('p2sr-test-latency-' + [guid]::NewGuid().ToString('N').Substring(0, 8))
$data = Join-Path $folder 'P2SR Client'
New-Item -ItemType Directory -Force -Path $data | Out-Null
$options = '"1 top 0 0.05 input_delay=with_high render_time=1 delay_graph=1"'
$lines = @('version = 2', 'feature_newer_dxvk = 1') + ('cm', 'fullgame', 'practice' | ForEach-Object { "hud.$_.performance = $options" })
[IO.File]::WriteAllText((Join-Path $data 'config.ini'), (($lines | ForEach-Object { "$_`n" }) -join ''))

$arguments = @{ Script = (Join-Path $PSScriptRoot 'hud_latency.cfg'); Installed = $true; DataFolder = $folder; TimeoutSeconds = 400 }
if ($Build) { $arguments.Build = $Build }
if ($Game) { $arguments.Game = $Game }
& (Join-Path $repo 'scripts/game_test.ps1') @arguments | Out-Null
if ($LASTEXITCODE -ne 0) {
    Write-Host "FAIL: the game test itself failed (user data in $folder)"
    exit 1
}

& (Join-Path $PSScriptRoot 'timescale.ps1') -Folder $data
$passed = $LASTEXITCODE -eq 0
Get-Content -LiteralPath (Join-Path $data 'logs/console.log') | Where-Object { $_ -match 'hud values|trace summary|latency timings|frames; from the frame' } | ForEach-Object { Write-Host $_ }
Write-Host "user data kept in $folder"
exit $(if ($passed) { 0 } else { 1 })

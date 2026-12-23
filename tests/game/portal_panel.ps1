#!/usr/bin/env pwsh
# portals on a moving panel: runs tests/game/portal_panel.cfg through
# scripts/game_test.ps1 and checks that the portals landed on sp_a1_intro6's
# moving wall panel and that no frame of the trace took longer than
# -LimitMs (the frame cap is 60 a second, so a frame is 16.7 ms). Exit code 0
# when both hold.
#
#   pwsh tests/game/portal_panel.ps1
#   pwsh tests/game/portal_panel.ps1 -Folder <a kept user data folder>   (only the report)
param(
    [string]$Build = '',
    [string]$Game = '',
    [string]$Folder = '',
    [double]$LimitMs = 25
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)

if (-not $Folder) {
    $arguments = @{ Script = (Join-Path $PSScriptRoot 'portal_panel.cfg'); KeepData = $true; TimeoutSeconds = 300 }
    if ($Build) { $arguments.Build = $Build }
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
    $Folder = $kept.Groups[1].Value.Trim()
}

# the placements, from the client's portal_placed events: the panel's are
# those near 288 256 184.
$log = Join-Path $Folder 'logs/test.log'
$console = Join-Path $Folder 'logs/console.log'
$source = if (Test-Path -LiteralPath $console) { $console } else { $log }
$placed = @(
    Get-Content -LiteralPath $source |
        ForEach-Object { [regex]::Match($_, 'event portal_placed .*pos=(\S+) (\S+) (\S+)') } |
        Where-Object Success
)
$panel = @(
    $placed |
        Where-Object {
            [Math]::Abs([double]$_.Groups[1].Value - 288) -lt 8 -and [Math]::Abs([double]$_.Groups[3].Value - 184) -lt 8
        }
)
Write-Host ("placements: {0}, on the panel: {1}" -f $placed.Count, $panel.Count)

$trace = Join-Path $Folder 'logs/frame_metrics.csv'
if (-not (Test-Path -LiteralPath $trace)) {
    Write-Host "FAIL: no frame_metrics.csv in $Folder"
    exit 1
}
$frames = @(Import-Csv -LiteralPath $trace | ForEach-Object { [double]$_.frame_ms })
$slow = @($frames | Where-Object { $_ -gt $LimitMs })
$sorted = @($frames | Sort-Object)
Write-Host (
    'frames: {0}, median {1:0.00} ms, slowest {2:0.00} ms' -f $frames.Count, $sorted[[int]($sorted.Count / 2)],
        $sorted[-1]
)

if ($panel.Count -lt 2) {
    Write-Host 'FAIL: the portals didn''t land on the panel'
    exit 1
}
if ($slow.Count) {
    Write-Host (
        "FAIL: {0} frames over {1} ms: {2}" -f $slow.Count, $LimitMs, (
            ($slow | ForEach-Object { '{0:0.0}' -f $_ }) -join ' '
        )
    )
    exit 1
}
Write-Host 'PASS'
exit 0

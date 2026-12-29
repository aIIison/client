#!/usr/bin/env pwsh
# A coop guest's portal on a panel: runs
# tests/game/coop_guest_panel_portal_host.cfg and _guest.cfg through
# scripts/coop_test.ps1, then checks in both console.logs that the guest's
# portal_placed events are the server's (the host's lines for player 1): as
# many, in the same order, each the same portal within a unit of the same
# place, and the first one on the panel. Exit code 0 when all of it holds.
#
#   powershell -NoProfile -File tests/game/coop_guest_panel_portal.ps1
param(
    [string]$Build = '',
    [string]$Game = ''
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)

$arguments = @{
    HostScript  = Join-Path $PSScriptRoot 'coop_guest_panel_portal_host.cfg'
    GuestScript = Join-Path $PSScriptRoot 'coop_guest_panel_portal_guest.cfg'
    KeepData    = $true
}
if ($Build) { $arguments.Build = $Build }
if ($Game) { $arguments.Game = $Game }
$output = & (Join-Path $repo 'scripts/coop_test.ps1') @arguments 6>&1 | ForEach-Object { "$_" }
$passed = $LASTEXITCODE -eq 0
$output | ForEach-Object { Write-Host $_ }
if (-not $passed) {
    Write-Host 'FAIL: the coop test itself failed'
    exit 1
}

# one side's placements by a player, from the last run (a crashed one starts over).
function Get-Placement([string]$Side, [int]$Player) {
    $kept = $output |
        ForEach-Object { [regex]::Match($_, "^$Side user data kept in (.+)$") } |
        Where-Object Success |
        Select-Object -Last 1
    Get-Content -LiteralPath (Join-Path $kept.Groups[1].Value.Trim() 'logs/console.log') |
        ForEach-Object { [regex]::Match($_, "event portal_placed player=$Player portal=(\d+) pos=(\S+) (\S+) (\S+)") } |
            Where-Object Success |
        ForEach-Object {
            [pscustomobject]@{
                Portal = $_.Groups[1].Value
                Place = @([double]$_.Groups[2].Value, [double]$_.Groups[3].Value, [double]$_.Groups[4].Value)
            }
        }
}
$server = @(Get-Placement 'host' 1)
$guest = @(Get-Placement 'guest' 0)

$failed = $server.Count -ne 3 -or $guest.Count -ne 3
Write-Host "placements: server $($server.Count), guest $($guest.Count), 3 expected"
for ($i = 0; $i -lt [Math]::Min($server.Count, $guest.Count); ++$i) {
    $same = $server[$i].Portal -eq $guest[$i].Portal
    foreach ($axis in 0..2) {
        if ([Math]::Abs($server[$i].Place[$axis] - $guest[$i].Place[$axis]) -gt 1) { $same = $false }
    }
    Write-Host "$(if ($same) { 'ok' } else { 'FAIL' }): server portal $($server[$i].Portal) at $($server[$i].Place), guest portal $($guest[$i].Portal) at $($guest[$i].Place)"
    if (-not $same) { $failed = $true }
}
# the open panel's face is at x 1252; the wall behind the player is at 656.
if ($server.Count -and [Math]::Abs($server[0].Place[0] - 1252) -gt 16) {
    Write-Host 'FAIL: the first portal didn''t land on the panel'
    $failed = $true
}
if ($failed) { Write-Host 'FAIL'; exit 1 }
Write-Host 'PASS'
exit 0

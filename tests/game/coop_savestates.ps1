#!/usr/bin/env pwsh
# Instant savestates of an online coop host (docs/re/savestates_online.md):
# runs coop_savestates_host.cfg and coop_savestates_guest.cfg as two hidden
# copies through scripts/coop_test.ps1, then checks both consoles: every load
# worked, each sent the guest one full update, and the guest stayed connected
# and kept walking, with 100 ms of lag and with jitter and loss on top.
# Exit code 0 when every check passed. On a software renderer (WSL) the guest is too slow for loads
# this close together: some are refused, and the rest of the checks still count.
#
#   pwsh tests/game/coop_savestates.ps1
param(
    [string]$Build = '',
    [string]$Game = ''
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$arguments = @{
    HostScript            = Join-Path $PSScriptRoot 'coop_savestates_host.cfg'
    GuestScript           = Join-Path $PSScriptRoot 'coop_savestates_guest.cfg'
    HostInstantSavestates = $true
    KeepData              = $true
}
if ($Build) { $arguments.Build = $Build }
if ($Game) { $arguments.Game = $Game }
$output = & (Join-Path $repo 'scripts/coop_test.ps1') @arguments 6>&1 | ForEach-Object { "$_" }
$passed = $LASTEXITCODE -eq 0
$output | ForEach-Object { Write-Host $_ }

# the last run's folders; a run that started over left its own before them.
$folders = @{}
foreach ($line in $output) {
    if ($line -match '^(host|guest) user data kept in (.+)$') { $folders[$Matches[1]] = $Matches[2] }
}
if (-not $passed) {
    Write-Host "FAIL: the two games' own test failed"
    exit 1
}
$hostLines = @(Get-Content -LiteralPath (Join-Path $folders.host 'logs/console.log') -Encoding UTF8)
$guestLines = @(Get-Content -LiteralPath (Join-Path $folders.guest 'logs/console.log') -Encoding UTF8)

$failed = $false
function Test-Check([string]$name, [bool]$ok, [string]$detail) {
    if ($ok) { Write-Host "ok: $name ($detail)" } else { Write-Host "FAIL: $name ($detail)"; $script:failed = $true }
}

# each part of the host's run: its loads and the full updates it sent.
$part = ''
$loads = @{ lag = 0; loss = 0 }
$updates = @{ lag = 0; loss = 0 }
$refused = @()
foreach ($line in $hostLines) {
    if ($line -match '^\s*p2sr_loads (\w+)') { $part = $Matches[1]; continue }
    if ($line -match "savestate 1 couldn't|savestate: one is") { $refused += $line }
    if (-not $loads.ContainsKey($part)) { continue }
    if ($line -match 'savestate 1 loaded') { $loads[$part]++ }
    # the guest's name gets a (1), as both copies run on one account; the host's own client isn't counted.
    if ($line -match 'Sending full update to Client \(1\)') { $updates[$part]++ }
}
Test-Check 'no save or load was refused' ($refused.Count -eq 0) ($refused -join '; ')
foreach ($name in 'lag', 'loss') {
    Test-Check "every load worked, $name" ($loads[$name] -eq 26) "$($loads[$name]) of 26"
    Test-Check "one full update a load, $name" (
        $updates[$name] -eq $loads[$name]
    ) "$($updates[$name]) for $($loads[$name])"
}

# the guest walks: no two places in a row are the same.
$walks = $false
$places = @()
foreach ($line in $guestLines) {
    if ($line -match '^\s*p2sr_guest_walks') { $walks = $true }
    if ($walks -and $line -match 'setpos (\S+ \S+)') { $places += $Matches[1] }
}
$still = @(
    for ($index = 1; $index -lt $places.Count; ++$index) { if ($places[$index] -eq $places[$index - 1]) { $index } }
)
Test-Check 'the guest kept walking' (
    $places.Count -eq 70 -and $still.Count -eq 0
) "$($places.Count) places, stood still at $($still.Count)"
$lost = @($guestLines | Where-Object { $_ -match 'Disconnect|timed out|Connection to server' })
Test-Check 'the guest stayed connected' ($lost.Count -eq 0) ($lost -join '; ')

if ($failed) { Write-Host "FAIL (user data kept in $($folders.host) and $($folders.guest))"; exit 1 }
foreach ($folder in $folders.Values) { Remove-Item -LiteralPath $folder -Recurse -Force -ErrorAction Continue }
Write-Host 'PASS'

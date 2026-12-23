#!/usr/bin/env pwsh
# Savestates both players of online coop use (docs/re/coop.md, "Savestates over the link"): runs
# coop_savestates_guest_asks_host.cfg and coop_savestates_guest_asks_guest.cfg as two hidden copies through
# scripts/coop_test.ps1, then compares both consoles: after a load, the host's own or one its guest asked for,
# both games have the same splits and time, and a guest's request works only while the host allows it.
# Exit code 0 when every check passed. Windows only for now.
#
#   pwsh tests/game/coop_savestates_guest_asks.ps1
param(
    [string]$Build = '',
    [string]$Game = ''
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$arguments = @{
    HostScript            = Join-Path $PSScriptRoot 'coop_savestates_guest_asks_host.cfg'
    GuestScript           = Join-Path $PSScriptRoot 'coop_savestates_guest_asks_guest.cfg'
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

# the timer and splits a game printed at each "p2sr_side <name>": seconds, count and the splits panel's line.
function Get-Sides($lines) {
    $sides = @{}
    $name = ''
    foreach ($line in $lines) {
        if ($line -match '^\s*p2sr_side (\w+)') { $name = $Matches[1]; $sides[$name] = @{}; continue }
        if (-not $name) { continue }
        if ($line -match '\]\s+timer: (\w+) on \S+, (?:(\d+):)?([\d.]+), (\d+) splits') {
            $sides[$name].State = $Matches[1]
            $sides[$name].Seconds = 60 * [int]$Matches[2] + [double]$Matches[3]
            $sides[$name].Count = [int]$Matches[4]
        }
        if ($line -match 'hud splits: (.+)$') { $sides[$name].Splits = $Matches[1]; $name = '' }
    }
    $sides
}
$hostSides = Get-Sides $hostLines
$guestSides = Get-Sides $guestLines

# when a game printed each side, in seconds of the day, which both games on this PC share.
function Add-Clocks($sides, [string]$folder) {
    foreach ($line in Get-Content -LiteralPath (Join-Path $folder 'logs/p2sr.log') -Encoding UTF8) {
        if ($line -match '^(\d+):(\d+):([\d.]+) .*test: echo p2sr_side (\w+)' -and $sides[$Matches[4]]) {
            $sides[$Matches[4]].Clock = 3600 * [int]$Matches[1] + 60 * [int]$Matches[2] + [double]$Matches[3]
        }
    }
}
Add-Clocks $hostSides $folders.host
Add-Clocks $guestSides $folders.guest
foreach ($name in 'first', 'host_loaded', 'guest_loaded') {
    $ours = $hostSides[$name]
    $theirs = $guestSides[$name]
    Test-Check "both timers run with four splits, $name" (
        $ours.State -eq 'running' -and $theirs.State -eq 'running' -and $ours.Count -eq 4 -and $theirs.Count -eq 4
    ) "host $($ours.State) $($ours.Count), guest $($theirs.State) $($theirs.Count)"
    Test-Check "the same splits, $name" (
        $ours.Splits -and $ours.Splits -eq $theirs.Splits
    ) "host $($ours.Splits) | guest $($theirs.Splits)"
    # the guest printed its own a little later; the timers have to be just as far apart.
    $later = ($theirs.Clock - $ours.Clock + 86400) % 86400
    $ahead = $theirs.Seconds - $ours.Seconds
    Test-Check "the same time, $name" (
        [Math]::Abs($ahead - $later) -lt 0.3
    ) "host $($ours.Seconds) s, guest $($theirs.Seconds) s, printed $([Math]::Round($later, 2)) s later"
}
# the load went back from 37 s to 18: far less time passed on the timer than on the clock.
$passed_on_clock = ($guestSides.host_loaded.Clock - $guestSides.first.Clock + 86400) % 86400
$passed_on_timer = $guestSides.host_loaded.Seconds - $guestSides.first.Seconds
Test-Check "the host's load took the guest's time back" (
    $passed_on_timer -lt $passed_on_clock - 5
) "$([Math]::Round($passed_on_timer, 2)) s on its timer in $([Math]::Round($passed_on_clock, 2)) s"

# what the guest reads, in this order.
$expected = @(
    'your host saved savestate 1', 'your host loaded savestate 1', 'savestate 2 saved', 'savestate 2 loaded',
    'savestate 1 loaded', "savestate 3 wasn't saved: your host refuses guest savestates"
)
$read = @($guestLines | Where-Object { $_ -match '\[p2sr\] (your host \w+ )?savestate \d' })
Test-Check 'the guest reads what happened' (
    $read.Count -eq $expected.Count -and -not @(
        for ($index = 0; $index -lt $read.Count; ++$index) { if (-not $read[$index].Contains($expected[$index])) { $index } }
    ).Count
) ($read -join '; ')
$for_guest = @($hostLines | Where-Object { $_ -match 'savestate \d (saved|loaded) for your coop guest' })
Test-Check 'the host reads what it did for its guest' ($for_guest.Count -eq 3) ($for_guest -join '; ')

if ($failed) { Write-Host "FAIL (user data kept in $($folders.host) and $($folders.guest))"; exit 1 }
foreach ($folder in $folders.Values) { Remove-Item -LiteralPath $folder -Recurse -Force -ErrorAction Continue }
Write-Host 'PASS'

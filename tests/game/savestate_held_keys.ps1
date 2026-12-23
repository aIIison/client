#!/usr/bin/env pwsh
# Held keys across a savestate or bookmark load: runs
# tests/game/savestate_held_keys.cfg through scripts/game_test.ps1 with
# instant savestates and a user data folder of its own, then checks the run's
# console.log: +forward held through a load walks on, +duck held only at the
# save is up after the load, +forward held only at the save leaves the player
# standing. Exit code 0 when every check passed.
#
#   pwsh tests/game/savestate_held_keys.ps1
param(
    [string]$Build = '',
    [string]$Game = ''
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
. (Join-Path $repo 'scripts/lib/test_settings.ps1')

$data = Join-Path ([IO.Path]::GetTempPath()) ('p2sr-test-data-' + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Force -Path $data | Out-Null
Write-TestSettings $data @()

$arguments = @{
    Script = (Join-Path $PSScriptRoot 'savestate_held_keys.cfg')
    DataFolder = $data
    TimeoutSeconds = 300
    InstantSavestates = $true
}
if ($Build) { $arguments.Build = $Build }
if ($Game) { $arguments.Game = $Game }
$output = & (Join-Path $repo 'scripts/game_test.ps1') @arguments 6>&1 | ForEach-Object { "$_" }
$output | ForEach-Object { Write-Host $_ }
if ($LASTEXITCODE -ne 0) {
    Write-Host "FAIL: the game test itself failed (user data kept in $data)"
    exit 1
}

$lines = @(Get-Content -LiteralPath (Join-Path $data 'logs/console.log') -Encoding UTF8)
$failed = $false
function Test-Check([string]$name, [bool]$ok, [string]$detail) {
    if ($ok) { Write-Host "ok: $name ($detail)" } else { Write-Host "FAIL: $name ($detail)"; $script:failed = $true }
}

# after each marker: the first getpos line's position, and the buttons of
# the frame lines up to the next marker.
$places = @{}
$buttons = @{}
$marker = ''
foreach ($line in $lines) {
    $found = [regex]::Match($line, 'p2sr_held (\w+)')
    if ($found.Success -and $line -notmatch '^\s*echo') {
        $marker = $found.Groups[1].Value; $buttons[$marker] = @(); continue
    }
    if (-not $marker) { continue }
    $place = [regex]::Match($line, 'setpos (-?[0-9.]+) (-?[0-9.]+) (-?[0-9.]+)')
    if ($place.Success -and -not $places.ContainsKey($marker)) {
        $places[$marker] = @([double]$place.Groups[1].Value, [double]$place.Groups[2].Value)
    }
    $frame = [regex]::Match($line, 'event frame .* buttons=0x([0-9a-f]+)')
    if ($frame.Success) { $buttons[$marker] += [Convert]::ToInt32($frame.Groups[1].Value, 16) }
}
function Get-Distance([string]$from, [string]$to) {
    if (-not $places.ContainsKey($from) -or -not $places.ContainsKey($to)) { return -1 }
    return [math]::Sqrt(
        [math]::Pow($places[$from][0] - $places[$to][0], 2) + [math]::Pow($places[$from][1] - $places[$to][1], 2)
    )
}
function Test-Buttons([string]$name, [string]$marker, [int]$bit, [bool]$down) {
    $seen = @($buttons[$marker])
    $ok = $seen.Count -gt 0 -and @($seen | Where-Object { (($_ -band $bit) -ne 0) -ne $down }).Count -eq 0
    Test-Check $name $ok ("buttons " + (($seen | ForEach-Object { '0x{0:x}' -f $_ }) -join ' '))
}

$walked = Get-Distance 'savestate_forward_a' 'savestate_forward_b'
Test-Check 'savestate: +forward held through the load walks on' ($walked -gt 20) "moved $walked"
Test-Buttons 'savestate: +forward is down after the load' 'savestate_forward_a' 0x8 $true
Test-Buttons 'savestate: +duck held only at the save is up' 'savestate_duck' 0x4 $false
$stood = Get-Distance 'savestate_stand_a' 'savestate_stand_b'
Test-Check 'savestate: +forward held only at the save stays up (#801)' ($stood -ge 0 -and $stood -lt 1) "moved $stood"
$walked = Get-Distance 'bookmark_forward_a' 'bookmark_forward_b'
Test-Check 'bookmark: +forward held through the load walks on' ($walked -gt 20) "moved $walked"
Test-Buttons 'bookmark: +duck held only at the save is up' 'bookmark_duck' 0x4 $false
$loads = @($lines | Where-Object { $_ -match 'savestate \d loaded in' }).Count
Test-Check 'every savestate load worked' ($loads -eq 3) "$loads loads"

if ($failed) {
    Write-Host "user data kept in $data"
    exit 1
}
Remove-Item -LiteralPath $data -Recurse -Force -ErrorAction Continue
Write-Host 'PASS'
exit 0

#!/usr/bin/env pwsh
# A workshop map in the client's own folder, <user data>/workshop: it loads, its save, its demo and an instant savestate load, it is out of
# the game's reach in an official coop map and back after it. A coop workshop map there loads and restarts in split
# screen. Copies the smallest workshop maps of this PC's game, or the single player one of -Map and the coop one of
# -CoopMap, under numbers the game doesn't have. The folder's path holds "portal2", which the game's
# file system looks for. Exit code 0 on PASS, 2 when there is no map.
#
#   pwsh tests/game/workshop_own_map.ps1 [-Map <file.bsp>] [-CoopMap <file.bsp>]
param(
    [string]$Map = '',
    [string]$CoopMap = '',
    [string]$Build = '',
    [string]$Game = '',
    [switch]$KeepData
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
. (Join-Path $repo 'scripts/lib/game_process.ps1')
. (Join-Path $repo 'scripts/lib/test_settings.ps1')

if (-not $Build) { $Build = Get-BuildFolder }
if (-not $Game) {
    try { $Game = Find-GameRoot } catch { Write-Host 'skipped: Portal 2 not found; pass -Game <folder>'; exit 2 }
}

# a map both players start in has an info_coop_spawn among its entities, its first part.
function Test-CoopMap([string]$path) {
    $reader = New-Object IO.BinaryReader ([IO.File]::OpenRead($path))
    try {
        $reader.BaseStream.Position = 8
        $start = $reader.ReadInt32()
        $length = $reader.ReadInt32()
        $reader.BaseStream.Position = $start
        return [Text.Encoding]::ASCII.GetString($reader.ReadBytes($length)) -match 'info_coop_spawn'
    } finally {
        $reader.Dispose()
    }
}

$workshop = Join-Path $Game 'portal2/maps/workshop'
if ($Map) {
    $source = Get-Item -LiteralPath $Map
} else {
    $source = Get-ChildItem -LiteralPath $workshop -Filter '*.bsp' -Recurse -File -ErrorAction SilentlyContinue |
        Sort-Object Length | Where-Object { -not (Test-CoopMap $_.FullName) } | Select-Object -First 1
}
if (-not $source) { Write-Host "skipped: no single player workshop map in $workshop; subscribe to one"; exit 2 }

if ($CoopMap) {
    $coopSource = Get-Item -LiteralPath $CoopMap
} else {
    $coopSource = Get-ChildItem -LiteralPath $workshop -Filter '*.bsp' -Recurse -File -ErrorAction SilentlyContinue |
        Sort-Object Length | Where-Object { Test-CoopMap $_.FullName } | Select-Object -First 1
}
if (-not $coopSource) { Write-Host "skipped: no coop workshop map in $workshop; subscribe to one"; exit 2 }

# the client's folder as a download leaves it.
$own = 'workshop/1/Own_Map'
$coop = 'workshop/2/Own_Coop_Map'
$name = 'p2sr-portal2-own-map-' + [guid]::NewGuid().ToString('N')
$script = Join-Path ([IO.Path]::GetTempPath()) "$name.cfg"
$data = Join-Path ([IO.Path]::GetTempPath()) $name
New-Item -ItemType Directory -Force -Path (Join-Path $data 'workshop/maps/workshop/1') | Out-Null
Copy-Item -LiteralPath $source.FullName -Destination (Join-Path $data "workshop/maps/$own.bsp")
New-Item -ItemType Directory -Force -Path (Join-Path $data 'workshop/maps/workshop/2') | Out-Null
Copy-Item -LiteralPath $coopSource.FullName -Destination (Join-Path $data "workshop/maps/$coop.bsp")

# the client's index of the maps it has seen, which knows the second one as a coop map.
Set-Content -LiteralPath (Join-Path $data 'workshop/index.json') -Value '{"maps":{"2":{"coop":true}}}' -Encoding ASCII
Write-TestSettings $data @('console_details = 1', 'feature_leaderboards = 0', 'feature_auto_demos = 0')

$loaded = 'p2sr_wait_event map_loaded 120', 'p2sr_wait_event level_start 60', "p2sr_expect_state map $own"

# the map, a save of it and a demo.
$lines = @('p2sr_wait 30', 'echo MARK map', "map $own") + $loaded
$lines += 'p2sr_wait_seconds 2', 'save p2sr_own_map', 'p2sr_wait_seconds 2'
$lines += 'record p2sr_own_map', 'p2sr_wait_seconds 4', 'stop', 'p2sr_wait 30'
$lines += 'echo MARK save', 'load p2sr_own_map', 'p2sr_wait_event level_start 120', "p2sr_expect_state map $own"
$lines += 'p2sr_wait_seconds 1', 'disconnect', 'p2sr_wait 120'
$lines += 'echo MARK demo', 'playdemo p2sr_own_map', 'p2sr_wait_event map_loaded 120', 'p2sr_wait 60'
$lines += 'p2sr_expect_state demo_playback 1', "p2sr_expect_state map $own"
$lines += 'stopdemo', 'p2sr_wait 120', 'disconnect', 'p2sr_wait 120'

# coop on this machine, and single player again.
$lines += 'echo MARK coop', 'ss_map mp_coop_doors', 'p2sr_wait_event map_loaded 180', 'p2sr_wait_seconds 5'
$lines += 'path', 'disconnect', 'p2sr_wait 180'
$lines += 'echo MARK own coop map', "ss_map $coop", 'p2sr_wait_event map_loaded 180', 'p2sr_wait_event level_start 120'
$lines += "p2sr_expect_state map $coop", 'p2sr_expect_state coop_role host', 'p2sr_wait_seconds 5'

# its restart, past the pre-run check, which asks about the instant savestates.
$lines += 'echo MARK its restart', 'p2sr_restart', 'p2sr_wait 30', 'p2sr_ui_probe preflight "play()"'
$lines += 'p2sr_wait_event level_start 120', "p2sr_expect_state map $coop"
$lines += 'p2sr_wait_seconds 5', 'disconnect', 'p2sr_wait 180'
$lines += 'echo MARK after coop', "map $own"
$lines += $loaded

# an instant savestate, and the map once more after it.
$lines += 'echo MARK savestate', 'p2sr_mode practice', 'p2sr_wait 60', 'p2sr_save 1', 'p2sr_wait 60'
$lines += 'p2sr_load 1', 'p2sr_wait 60', "p2sr_expect_state map $own", 'disconnect', 'p2sr_wait 120', "map $own"
$lines += $loaded + @('p2sr_wait_seconds 1', 'disconnect', 'p2sr_wait 60', 'p2sr_pass')
Set-Content -LiteralPath $script -Value ($lines -join "`n") -Encoding ASCII

$before = @(Get-ChildItem -LiteralPath $workshop -Directory -ErrorAction SilentlyContinue).Count
& (Join-Path $repo 'scripts/game_test.ps1') -Script $script -Build $Build -Game $Game -DataFolder $data -TimeoutSeconds 420 `
    -InstantSavestates
$ran = $LASTEXITCODE -eq 0
Remove-Item -LiteralPath $script -Force

$failed = $false
function Test-Check([string]$name, [bool]$ok, [string]$detail) {
    if ($ok) { Write-Host "ok: $name ($detail)" } else { Write-Host "FAIL: $name ($detail)"; $script:failed = $true }
}

Test-Check 'the game ran the script' $ran "exit code $LASTEXITCODE"

# what the search path did, in order: in at the start, out for coop before its map, in after it and after a savestate.
$log = @(Get-Content -LiteralPath (Join-Path $data 'logs/console.log') -Encoding UTF8)
$steps = @($log | Select-String -Pattern "MARK |own maps are |Host_NewGame on map" |
    ForEach-Object { $_.Line })
$folder = @($log | Select-String -Pattern "own maps are (found|not found)" | ForEach-Object { $_.Matches[0].Groups[1].Value })
Test-Check 'the folder is out only in an official coop map' (($folder -join ', ') -eq 'found, not found, found, found') ($folder -join ', ')

$savestate = @($log | Where-Object { $_ -match '\[p2sr\] savestate 1 loaded' }).Count
Test-Check 'the savestate loaded' ($savestate -eq 1) "$savestate of 1"

$out = @($log | Select-String -SimpleMatch 'own maps are not found')
$server = @($log | Select-String -SimpleMatch 'Host_NewGame on map mp_coop_doors')
$early = $out.Count -eq 1 -and $server.Count -eq 1 -and $out[0].LineNumber -lt $server[0].LineNumber
Test-Check 'it is out before the coop map loads' $early "line $($out.LineNumber) of the log, the map at $($server.LineNumber)"

$after = @(Get-ChildItem -LiteralPath $workshop -Directory -ErrorAction SilentlyContinue).Count
Test-Check "the game's workshop folder is as it was" ($before -eq $after) "$before folders, then $after"

if ($failed -or $KeepData) {
    $steps | ForEach-Object { Write-Host "  $_" }
    Write-Host "user data kept in $data"
} else {
    Remove-Item -LiteralPath $data -Recurse -Force -ErrorAction Continue
}
if ($failed) { exit 1 }
Write-Host 'PASS'
exit 0

#!/usr/bin/env pwsh
# The Workshop page with what Steam really answers: the first popular map's facts, description and comments, then a map
# in the client's own folder that is played, with its picture on the loading screen, and deleted. It needs Steam signed in and online;
# it only reads: no vote, no subscription, no download. The map is a copy of the smallest workshop map of this PC's game,
# with the number of another item (Solicitude), so its name shows that Steam was asked.
# Exit code 0 on PASS, 2 when there is no map.
#
#   pwsh tests/game/workshop_card.ps1 [-KeepData]
param(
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

$workshop = Join-Path $Game 'portal2/maps/workshop'
$source = Get-ChildItem -LiteralPath $workshop -Filter '*.bsp' -Recurse -File -ErrorAction SilentlyContinue |
    Where-Object { Test-Path (Join-Path $_.DirectoryName 'thumb*.jpg') } | Sort-Object Length | Select-Object -First 1
if (-not $source) { Write-Host "skipped: no workshop map with a picture in $workshop; subscribe to one"; exit 2 }

# the client's folder as a download leaves it.
$name = 'p2sr-workshop-card-' + [guid]::NewGuid().ToString('N')
$script = Join-Path ([IO.Path]::GetTempPath()) "$name.cfg"
$data = Join-Path ([IO.Path]::GetTempPath()) $name
$own = Join-Path $data 'workshop/maps/workshop/1'
New-Item -ItemType Directory -Force -Path $own | Out-Null
Copy-Item -LiteralPath $source.FullName -Destination (Join-Path $own 'own_map.bsp')
$picture = Get-ChildItem -LiteralPath $source.DirectoryName -Filter 'thumb*.jpg' | Select-Object -First 1
Copy-Item -LiteralPath $picture.FullName -Destination (Join-Path $own 'thumb3628965007.jpg')
Write-TestSettings $data @('console_details = 1', 'feature_leaderboards = 0', 'feature_auto_demos = 0')

$lines = @(
    'p2sr_wait 300', 'echo MARK popular', 'p2sr_ui_probe main_menu "select(3)"', 'p2sr_wait 60'
    'p2sr_ui_probe workshop "list(2)"', 'p2sr_wait_seconds 8', 'p2sr_test_workshop_page'
    'p2sr_test_capture workshop_card_popular', 'p2sr_wait 5'
    # Steam's lists hold only the client's own map now.
    'echo MARK own', 'p2sr_ui_probe workshop "back()"', 'p2sr_wait 60', 'p2sr_test_workshop 1'
    'p2sr_ui_probe main_menu "select(3)"', 'p2sr_wait_seconds 5', 'p2sr_test_workshop_page'
    'echo MARK load', 'p2sr_ui_probe workshop "play()"'
    'p2sr_wait 2', 'p2sr_test_capture workshop_card_load'
    'p2sr_wait_event map_loaded 120', 'p2sr_wait_event level_start 60', 'p2sr_expect_state map workshop/1/own_map'
    'p2sr_wait_seconds 2', 'disconnect', 'p2sr_wait 180'
    'echo MARK delete', 'p2sr_ui_probe main_menu "select(3)"', 'p2sr_wait_seconds 2'
    'p2sr_ui_probe workshop "press_file()"', 'p2sr_wait 60', 'p2sr_test_capture workshop_card_delete', 'p2sr_wait 5'
    'p2sr_ui_probe workshop "delete()"', 'p2sr_wait_seconds 3', 'p2sr_test_workshop_page'
    'p2sr_test_capture workshop_card_deleted', 'p2sr_wait 5', 'p2sr_pass'
)
Set-Content -LiteralPath $script -Value ($lines -join "`n") -Encoding ASCII

$before = @(Get-ChildItem -LiteralPath $workshop -Recurse -File).Count
& (Join-Path $repo 'scripts/game_test.ps1') -Script $script -Build $Build -Game $Game -DataFolder $data -TimeoutSeconds 300
$ran = $LASTEXITCODE -eq 0
Remove-Item -LiteralPath $script -Force

$failed = $false
function Test-Check([string]$name, [bool]$ok, [string]$detail) {
    if ($ok) { Write-Host "ok: $name ($detail)" } else { Write-Host "FAIL: $name ($detail)"; $script:failed = $true }
}

$log = @(Get-Content -LiteralPath (Join-Path $data 'logs/console.log') -Encoding UTF8)
$shown = @($log | Where-Object { $_ -match 'workshop page: (open|closed), list|workshop card:' })
$cards = @($log | Select-String -Pattern 'workshop card: described (\d), (\d+) comments, subscribers (\S+)')

Test-Check 'the game ran the script' $ran "exit code $LASTEXITCODE"
Test-Check 'the popular map has a description' ($cards.Count -gt 0 -and $cards[0].Matches[0].Groups[1].Value -eq '1') "$($cards[0])"
Test-Check 'its subscribers are known' ($cards.Count -gt 0 -and $cards[0].Matches[0].Groups[3].Value -match '^\d') "$($cards[0])"
$index = Get-Content -LiteralPath (Join-Path $data 'workshop/index.json') -Raw -Encoding UTF8
Test-Check 'Steam named the own map' ($index -match '"name": "Solicitude"') 'index.json'
$files = @($log | Select-String -Pattern 'workshop page: .*, marked Map 1, file (\S*), PB' | ForEach-Object { $_.Matches[0].Groups[1].Value })
Test-Check 'the page has its file, then not any more' (($files -join '|') -eq 'workshop/1/own_map|') ($files -join '|')
Test-Check 'the map and its picture are deleted' (-not (Test-Path (Join-Path $own '*'))) $own

$after = @(Get-ChildItem -LiteralPath $workshop -Recurse -File).Count
Test-Check "the game's workshop folder is as it was" ($before -eq $after) "$before files, then $after"

if ($failed -or $KeepData) {
    $shown | ForEach-Object { Write-Host "  $_" }
    Write-Host "user data kept in $data"
} else {
    Remove-Item -LiteralPath $data -Recurse -Force -ErrorAction Continue
}
if ($failed) { exit 1 }
Write-Host 'PASS'
exit 0

# What the pictures in <user data>/logs/ have to show (-KeepData):
# - workshop_card_popular.bmp: the facts, the description and the comments, the map's picture blurred behind the page;
# - workshop_card_load.bmp: the loading screen over the map's blurred picture, its author under its name;
# - workshop_card_delete.bmp: the question before deleting; workshop_card_deleted.bmp: Download in the place of Delete.

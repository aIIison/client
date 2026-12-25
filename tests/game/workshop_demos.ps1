#!/usr/bin/env pwsh
# Demos of a workshop map: every attempt's is filed in the demos folder under the map's file name, the newest plays from
# the Demos screen, and a recording whose file can't be opened doesn't count as one. A folder with the first recording's
# name makes that file fail, and `record` into a folder that isn't there the player's own. Takes the smallest single
# player workshop map of this PC's game, or the one of -Map. Exit code 0 on PASS, 2 when there is none.
#
#   pwsh tests/game/workshop_demos.ps1 [-Map workshop/<number>/<name>]
#
# With -KeepData, logs/workshop_no_file.bmp must show the HUD without "Recording demo", and logs/workshop_recorded.bmp
# with it.
param(
    [string]$Map = '',
    [string]$Build = '',
    [string]$Game = '',
    [switch]$KeepData
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
. (Join-Path $repo 'scripts/lib/game_process.ps1')

if (-not $Build) {
    $Build = Join-Path $repo $(if ($onWindows) { 'build/vs2022-x86/Release' } else { 'build/linux-x86' })
}
if (-not $Game) {
    try { $Game = Find-GameRoot } catch { Write-Host 'skipped: Portal 2 not found; pass -Game <folder>'; exit 2 }
}

# whether both players start in this map. its entities, a text, are the first part the file's header names: where it
# starts and how long it is, after the magic and the version.
function Test-CoopMap([string]$path) {
    $reader = New-Object IO.BinaryReader ([IO.File]::OpenRead($path))
    try {
        $reader.BaseStream.Position = 8
        $start = $reader.ReadInt32()
        $length = $reader.ReadInt32()
        $reader.BaseStream.Position = $start
        $entities = [Text.Encoding]::ASCII.GetString($reader.ReadBytes($length))
    } finally {
        $reader.Dispose()
    }
    return $entities -match 'info_coop_spawn'
}

# the game's workshop maps, which its test profile sees as its own (scripts/lib/game_process.ps1). only a plain name is
# one word on a console line, and stays as it is in a demo's name.
$workshop = Join-Path $Game 'portal2/maps/workshop'
if (-not $Map) {
    $found = Get-ChildItem -LiteralPath $workshop -Filter '*.bsp' -Recurse -File -ErrorAction SilentlyContinue |
        Sort-Object Length |
        Where-Object { $_.BaseName -match '^[a-z0-9_-]{1,60}$' -and -not (Test-CoopMap $_.FullName) } |
        Select-Object -First 1
    if (-not $found) { Write-Host "skipped: no single player workshop map in $workshop; subscribe to one"; exit 2 }
    $Map = "workshop/$($found.Directory.Name)/$($found.BaseName)"
}
if (-not (Test-Path -LiteralPath (Join-Path $Game "portal2/maps/$Map.bsp"))) { Write-Host "skipped: no $Map"; exit 2 }
Write-Host "the workshop map: $Map"

$name = 'p2sr-workshop-demos-' + [guid]::NewGuid().ToString('N')
$script = Join-Path ([IO.Path]::GetTempPath()) "$name.cfg"
$data = Join-Path ([IO.Path]::GetTempPath()) $name
$leaf = Split-Path -Leaf $Map
$blocked = "p2sr_${leaf}_1.dem"

# the first attempt gets no file, and neither does the player's own demo.
$lines = @('p2sr_wait 30', 'p2sr_debug_events 1', "map $Map")
$lines += 'p2sr_wait_event map_loaded 120', 'p2sr_wait_event level_start 60', "p2sr_expect_state map $Map"
$lines += 'p2sr_wait_seconds 3', 'p2sr_test_capture workshop_no_file'
$lines += 'record missing_folder/own', 'p2sr_wait_seconds 2'

# the next two do.
$lines += 'restart_level', 'p2sr_wait_event level_start 120', 'p2sr_wait_seconds 3'
$lines += 'p2sr_test_capture workshop_recorded', 'p2sr_wait_seconds 1'
$lines += 'restart_level', 'p2sr_wait_event level_start 120', 'p2sr_wait_seconds 10'

# the newest demo plays from the main menu's Demos.
$lines += 'disconnect', 'p2sr_wait 120', 'p2sr_ui_probe main_menu "select(3)"', 'p2sr_wait 30'
$lines += 'p2sr_ui_probe demos "play()"', 'p2sr_wait_event map_loaded 120', 'p2sr_wait 60'
$lines += 'p2sr_expect_state demo_playback 1', "p2sr_expect_state map $Map"
$lines += 'p2sr_playback stop', 'p2sr_wait 120', 'p2sr_expect_state demo_playback 0', 'p2sr_pass'

Set-Content -LiteralPath $script -Value ($lines -join "`n") -Encoding ASCII
Write-TestSettings $data @('feature_auto_demos = 1')
New-Item -ItemType Directory -Force -Path (Join-Path $data "demos/recording/$blocked") | Out-Null

$arguments = @{ Script = $script; Build = $Build; Game = $Game; DataFolder = $data; TimeoutSeconds = 420 }
& (Join-Path $repo 'scripts/game_test.ps1') @arguments
$ran = $LASTEXITCODE -eq 0
Remove-Item -LiteralPath $script -Force

$failed = $false
function Test-Check([string]$name, [bool]$ok, [string]$detail) {
    if ($ok) { Write-Host "ok: $name ($detail)" } else { Write-Host "FAIL: $name ($detail)"; $script:failed = $true }
}

# the script itself checks that the demo played, and on which map.
Test-Check 'the game ran the script' $ran "exit code $LASTEXITCODE"
$log = @(Get-Content -LiteralPath (Join-Path $data 'logs/console.log') -Encoding UTF8)

# each file that failed: the engine says so, and the client once.
foreach ($file in $blocked, 'missing_folder/own.dem') {
    $path = [regex]::Escape($file).Replace('/', '[\\/]')
    $engine = @($log | Where-Object { $_ -match "CDemoFile::Open: couldn't open file .*$path for writing" }).Count
    $client = @($log | Where-Object { $_ -match "\[p2sr\] demos: .*$path couldn't be opened" }).Count
    Test-Check "$file couldn't be opened" ($engine -eq 1 -and $client -eq 1) "engine $engine, client $client"
}

# neither was a recording for anyone, and the two after them are.
$pattern = [regex]::Escape($leaf)
$started = @($log | Select-String -Pattern 'event demo_start name=(.+) tick=' |
    ForEach-Object { $_.Matches[0].Groups[1].Value })
Test-Check 'only the two others recorded' (
    $started.Count -eq 2 -and $started[0] -match "p2sr_${pattern}_2$" -and $started[1] -match "p2sr_${pattern}_3$"
) ($started -join ', ')

# both demos are in the demos folder itself, by the map's file name, and whole.
$demos = @(Get-ChildItem -LiteralPath (Join-Path $data 'demos') -Filter '*.dem' -File)
$named = @($demos | Where-Object { $_.Name -match "^${pattern}_\d{8}-\d{6}_reset\.dem$" })
Test-Check 'each has a demo of its own' ($demos.Count -eq 2 -and $named.Count -eq 2) ($demos.Name -join ', ')

$validator = Join-Path $Build $(if ($onWindows) { 'demo_validator.exe' } else { 'demo_validator' })
foreach ($demo in $demos) {
    $report = @(& $validator --allow-development $demo.FullName)
    Test-Check "$($demo.Name) is whole and signed" ($LASTEXITCODE -eq 0) ($report -join ' | ')
}

# nothing else is left there.
$folders = @(Get-ChildItem -LiteralPath (Join-Path $data 'demos') -Directory)
Test-Check 'the map made no folder' ($folders.Count -eq 1) ($folders.Name -join ', ')
$left = @(Get-ChildItem -LiteralPath (Join-Path $data 'demos/recording') -Recurse)
Test-Check 'no recording is left' ($left.Count -eq 1 -and $left[0].Name -eq $blocked) ($left.Name -join ', ')

if ($failed -or $KeepData) {
    Write-Host "user data kept in $data"
} else {
    Remove-Item -LiteralPath $data -Recurse -Force -ErrorAction Continue
}
if ($failed) { exit 1 }
Write-Host 'PASS'
exit 0

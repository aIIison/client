#!/usr/bin/env pwsh
# The player's own recordings follow the moderators' Plugin Demo Data format
# and are signed however they end (#1018): a level change, a disconnect,
# "stop" and the game quitting. Runs tests/game/plugin_demo_data.cfg through
# scripts/game_test.ps1 with test_mod (examples/mods/test_mod) loaded, then
# checks every demo with the build's demo_validator. Exit code 0 when every
# check passed.
#
#   powershell -NoProfile -File tests/game/plugin_demo_data.ps1
param(
    [string]$Build = '',
    [string]$Game = ''
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
. (Join-Path $repo 'scripts/lib/game_process.ps1')
if (-not $Build) { $Build = if ($onWindows) { Join-Path $repo 'build/vs2022-x86/Release' } else { Join-Path $repo 'build/linux-x86' } }
$validator = Join-Path $Build $(if ($onWindows) { 'demo_validator.exe' } else { 'demo_validator' })
$library = Join-Path $Build $(if ($onWindows) { 'test_mod.dll' } else { 'test_mod.so' })
foreach ($needed in $validator, $library) {
    if (-not (Test-Path -LiteralPath $needed)) { Write-Host "skipped: no $needed; run scripts/build.ps1 first"; exit 2 }
}

# the run's own user data, never the player's, with test_mod in its mods folder.
$data = Join-Path ([IO.Path]::GetTempPath()) ('p2sr-test-data-' + [guid]::NewGuid().ToString('N'))
$mod = Join-Path $data 'mods/test_mod'
New-Item -ItemType Directory -Force -Path $mod | Out-Null
$data = (Resolve-Path -LiteralPath $data).Path
$leaf = Split-Path -Leaf $data
Copy-Item -Path (Join-Path $repo 'examples/mods/test_mod/*') -Exclude '*.c' -Destination $mod
Copy-Item -LiteralPath $library -Destination $mod
[IO.File]::WriteAllText((Join-Path $data 'config.ini'), "version = 2`nmods.test_mod = 1`n")
$script = Join-Path $data 'plugin_demo_data.cfg'
$text = (Get-Content -LiteralPath (Join-Path $PSScriptRoot 'plugin_demo_data.cfg') -Raw).Replace('{DATA}', ($data -replace '\\', '/')).Replace('{LEAF}', $leaf)
[IO.File]::WriteAllText($script, $text)

$arguments = @{ Script = $script; DataFolder = $data; TimeoutSeconds = 480 }
if ($Build) { $arguments.Build = $Build }
if ($Game) { $arguments.Game = $Game }
$run = Start-Job -ScriptBlock {
    param($gameTest, $arguments)
    & $gameTest @arguments 6>&1 | ForEach-Object { "$_" }
    "game test exit $LASTEXITCODE"
} -ArgumentList (Join-Path $repo 'scripts/game_test.ps1'), $arguments

# "record pdd_level" writes into the game folder: the test profile's, which
# goes when the game closes. at the cfg's marker, copy its files out.
$copied = Join-Path $data 'level'
$deadline = (Get-Date).AddSeconds(470)
$profiles = Join-Path ([IO.Path]::GetTempPath()) 'p2sr-test'
while ((Get-Date) -lt $deadline -and $run.State -eq 'Running' -and -not (Test-Path -LiteralPath $copied)) {
    Start-Sleep -Seconds 1
    if (-not (Test-Path -LiteralPath $profiles)) { continue }
    foreach ($folder in Get-ChildItem -LiteralPath $profiles -Directory) {
        $console = Join-Path $folder.FullName 'portal2/console.log'
        if (-not (Test-Path -LiteralPath $console)) { continue }
        if (-not (Select-String -LiteralPath $console -SimpleMatch "pdd_copy_now $leaf" -Quiet)) { continue }
        New-Item -ItemType Directory -Force -Path $copied | Out-Null
        Get-ChildItem -LiteralPath (Join-Path $folder.FullName 'portal2') -Filter 'pdd_level*.dem' | Copy-Item -Destination $copied
        Write-Host "copied $(@(Get-ChildItem -LiteralPath $copied).Count) pdd_level demos out of the test profile"
        break
    }
}

$output = Receive-Job -Job $run -Wait
Remove-Job -Job $run
$output | ForEach-Object { Write-Host $_ }

$failed = $false
function Test-Check([string]$name, [bool]$ok, [string]$detail) {
    if ($ok) { Write-Host "ok: $name" } else { Write-Host "FAIL: $name ($detail)"; $script:failed = $true }
}
Test-Check 'the game test passed' (($output | Select-Object -Last 1) -eq 'game test exit 0') ''

$demos = @(
    (Join-Path $copied 'pdd_level.dem'),
    (Join-Path $copied 'pdd_level_2.dem'),
    (Join-Path $data 'pdd_stop.dem'),
    (Join-Path $data 'pdd_quit.dem')
)
foreach ($demo in $demos) {
    $name = Split-Path -Leaf $demo
    if (-not (Test-Path -LiteralPath $demo)) { Test-Check "$name was recorded" $false $demo; continue }
    $report = @(& $validator --allow-development $demo)
    $passed = $LASTEXITCODE -eq 0
    $report | ForEach-Object { Write-Host "  $_" }
    $detail = ($report | Select-Object -First 6) -join ' | '
    Test-Check "$name passes the validator" $passed $detail
    Test-Check "$name lists the client, the engine and test_mod as TestMod" (@($report -match '^  library: registered P2SR ').Count -eq 1 -and @($report -match '^  library: first-party bin/engine\.(dll|so) ').Count -eq 1 -and @($report -match '^  library: registered TestMod test_mod\.(dll|so) ').Count -eq 1) $detail
    Test-Check "$name carries test_mod's own data" (@($report -match 'data from TestMod').Count -eq 1) $detail
}

# without --allow-development the validator refuses the development key, as
# the moderators' check of a submission does.
if (Test-Path -LiteralPath $demos[2]) {
    & $validator $demos[2] | Out-Null
    Test-Check 'a development signature fails without --allow-development' ($LASTEXITCODE -eq 1) ''
}

if ($failed) {
    Write-Host "user data kept in $data"
    exit 1
}
Remove-Item -LiteralPath $data -Recurse -Force -ErrorAction SilentlyContinue
Write-Host 'PASS'
exit 0

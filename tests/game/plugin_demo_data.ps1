#!/usr/bin/env pwsh
# The player's own recordings follow the moderators' Plugin Demo Data format
# and are signed however they end: a level change, a disconnect,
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
. (Join-Path $repo 'scripts/lib/test_checks.ps1')
if (-not $Build) { $Build = Get-BuildFolder }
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
# a picture crosshair, drawn: a 1x1 PNG the demos record with its hash.
$pictures = Join-Path $data 'crosshairs'
New-Item -ItemType Directory -Force -Path $pictures | Out-Null
[IO.File]::WriteAllBytes(
    (
        Join-Path $pictures 'ring.png'
    ), [Convert]::FromBase64String(
        'iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAADUlEQVR42mNkYPhfDwAChwGA60e6kgAAAABJRU5ErkJggg=='
    )
)
Write-TestSettings $data "mods.test_mod = 1`nfeature_custom_crosshair = 1`ncrosshair_style = `"picture:ring`"`n"
$script = Join-Path $data 'plugin_demo_data.cfg'
$text = (Get-Content -LiteralPath (Join-Path $PSScriptRoot 'plugin_demo_data.cfg') -Raw).Replace('{LEAF}', $leaf)
[IO.File]::WriteAllText($script, $text)

$arguments = @{ Script = $script; DataFolder = $data; TimeoutSeconds = 480 }
if ($Build) { $arguments.Build = $Build }
if ($Game) { $arguments.Game = $Game }
$run = Start-Job -ScriptBlock {
    param($gameTest, $arguments)
    & $gameTest @arguments 6>&1 | ForEach-Object { "$_" }
    "game test exit $LASTEXITCODE"
} -ArgumentList (Join-Path $repo 'scripts/game_test.ps1'), $arguments

# "record" writes into the game folder: the test profile's, which goes when
# the game closes. the profile is the one whose console.log names this run;
# at each of the cfg's markers its demos are copied out, and pdd_quit,
# signed as the game quits, as long as the profile is there.
$copied = Join-Path $data 'recorded'
New-Item -ItemType Directory -Force -Path $copied | Out-Null
$deadline = (Get-Date).AddSeconds(470)
$profiles = Join-Path ([IO.Path]::GetTempPath()) 'p2sr-test'
$profile = $null
$quitLength = -1
while ((Get-Date) -lt $deadline -and $run.State -eq 'Running') {
    Start-Sleep -Milliseconds 100
    if (-not $profile) {
        if (-not (Test-Path -LiteralPath $profiles)) { continue }
        foreach ($folder in Get-ChildItem -LiteralPath $profiles -Directory -ErrorAction SilentlyContinue) {
            $console = Join-Path $folder.FullName 'portal2/console.log'
            if (
                (Test-Path -LiteralPath $console) -and
                    (Select-String -LiteralPath $console -SimpleMatch $leaf -Quiet -ErrorAction SilentlyContinue)
            ) {
                $profile = Join-Path $folder.FullName 'portal2'; break
            }
        }
        continue
    }
    $console = Join-Path $profile 'console.log'
    foreach (
        $marker in @{
            Name = 'pdd_copy_level'; Files = 'pdd_level*.dem'
        }, @{
            Name = 'pdd_copy_stop'; Files = 'pdd_stop.dem'
        }, @{
            Name = 'pdd_copy_load'; Files = 'pdd_load.dem'
        }
    ) {
        $done = Join-Path $copied ($marker.Name + '.done')
        if (
            (Test-Path -LiteralPath $done) -or
                -not (
                    Select-String -LiteralPath $console -SimpleMatch "$($marker.Name) $leaf" -Quiet -ErrorAction SilentlyContinue
                )
        ) {
            continue
        }
        Get-ChildItem -LiteralPath $profile -Filter $marker.Files | Copy-Item -Destination $copied
        New-Item -ItemType File -Path $done | Out-Null
    }
    # the game writes the file to its end, then the client appends the
    # signature as it quits: keep the newest whole copy.
    $quit = Join-Path $profile 'pdd_quit.dem'
    try {
        $length = (Get-Item -LiteralPath $quit -ErrorAction Stop).Length
        if ($length -ne $quitLength) {
            Copy-Item -LiteralPath $quit -Destination $copied -ErrorAction Stop; $quitLength = $length
        }
    } catch { }
}

$output = Receive-Job -Job $run -Wait
Remove-Job -Job $run
$output | ForEach-Object { Write-Host $_ }

$failed = $false
# the cfg ends with "quit" rather than p2sr_pass, so the run reports no PASS:
# its console.log shows it got there.
$log = Join-Path $data 'logs/console.log'
Test-Check 'the script ran to its quit' (
    (Test-Path -LiteralPath $log) -and (Select-String -LiteralPath $log -SimpleMatch "pdd_quitting $leaf" -Quiet)
) ''

# a build has the bundled DXVK once scripts/lib/dxvk.ps1 copied it in.
$dxvk = if ($onWindows) { 'dxvk/dxvk_d3d9.dll' } else { 'dxvk/libdxvk_d3d9.so' }
if (-not (Test-Path -LiteralPath (Join-Path $Build $dxvk))) {
    Write-Host "no $dxvk in the build: its check is skipped"; $dxvk = $null
}
$demos = @(
    (Join-Path $copied 'pdd_level.dem'),
    (Join-Path $copied 'pdd_level_2.dem'),
    (Join-Path $copied 'pdd_stop.dem'),
    (Join-Path $copied 'pdd_load.dem'),
    (Join-Path $copied 'pdd_quit.dem')
)
foreach ($demo in $demos) {
    $name = Split-Path -Leaf $demo
    if (-not (Test-Path -LiteralPath $demo)) { Test-Check "$name was recorded" $false $demo; continue }
    $report = @(& $validator --allow-development $demo)
    $passed = $LASTEXITCODE -eq 0
    $report | ForEach-Object { Write-Host "  $_" }
    $detail = ($report | Select-Object -First 6) -join ' | '
    Test-Check "$name passes the validator" $passed $detail
    # a level change and the game's quit end the level first.
    $end = if ($name -match '^pdd_(level|load|quit)\.dem$') { 'the level was over' } else { 'the recording stopped' }
    Test-Check "$name has every message of the client's" (
        $report -contains "  event history: complete until $end"
    ) $detail
    Test-Check "$name lists the client, the engine and test_mod as TestMod" (
        @($report -match '^  library: registered P2SR ').Count -eq 1 -and
            @($report -match '^  library: first-party bin/(linux32/)?engine\.(dll|so) ').Count -eq 1 -and
            @($report -match '^  library: registered TestMod test_mod\.(dll|so) ').Count -eq 1
    ) $detail
    Test-Check "$name carries test_mod's own data" (@($report -match 'data from TestMod').Count -eq 1) $detail
    # the bundled DXVK the client loads from its folder is listed as the
    # client's, by its path there.
    if ($dxvk) {
        Test-Check "$name lists the bundled DXVK from the client folder" (
            @($report -match "^  library: registered $([regex]::Escape($dxvk)) [0-9a-f]{64}$").Count -eq 1
        ) $detail
    }
}

# the crosshair's settings in pdd_stop.dem: every one at the start,
# the picture with the hash p2sr_demo_settings printed, the two changes made
# while it recorded at their ticks; one recorded value edited fails it.
$stop = Join-Path $copied 'pdd_stop.dem'
if (Test-Path -LiteralPath $stop) {
    $report = @(Get-DemoReport $validator $stop)
    $detail = (@($report -match 'crosshair|quickhud') | Select-Object -First 8) -join ' | '
    $names = 'crosshair_style', 'crosshair_size', 'crosshair_gap', 'crosshair_line_thickness', 'crosshair_outline',
        'crosshair_resolution_scale', 'crosshair_scaling',
        'crosshair_colour', 'quickhud_style', 'quickhud_blue', 'quickhud_orange'
    $missing = @($names | Where-Object { @($report -match "^  report: start, tick \d+: $_ = ").Count -ne 1 })
    Test-Check 'pdd_stop.dem has every crosshair and portal indicator setting at the start' (
        $missing.Count -eq 0
    ) (
        "missing: " + ($missing -join ', ') + " | $detail"
    )
    Test-Check 'pdd_stop.dem has the custom_crosshair row at the start' (
        @($report -match '^  report: start, tick \d+: custom_crosshair = 1 ').Count -eq 1
    ) $detail
    $log = Get-Content -LiteralPath (Join-Path $data 'logs/console.log')
    $printed = @(
        $log |
            ForEach-Object {
                [regex]::Match($_, '^\[p2sr\] demo setting: picture crosshair_style = ring\.png ([0-9a-f]{64})$')
            } |
            Where-Object Success |
            Select-Object -First 1
    )
    $hash = if ($printed.Count) { $printed[0].Groups[1].Value } else { 'none printed' }
    Test-Check 'pdd_stop.dem records the picture with the hash p2sr_demo_settings prints' (
        @($report -match "^  report: start, tick \d+: picture crosshair_style = ring\.png $hash$").Count -eq 1
    ) "printed $hash | $detail"
    Test-Check 'pdd_stop.dem records the changes made while recording, at their ticks' (
        @($report -match '^  report: change at tick \d+: crosshair_gap = 5$').Count -eq 1 -and
            @($report -match '^  report: change at tick \d+: crosshair_size = 9$').Count -eq 1
    ) $detail

    # one recorded value edited ("crosshair_size\0" "9" to "8").
    $bytes = [IO.File]::ReadAllBytes($stop)
    $pattern = [Text.Encoding]::ASCII.GetBytes("crosshair_size`09")
    $at = -1
    for ($index = 0; $index -le $bytes.Length - $pattern.Length -and $at -lt 0; $index++) {
        $match = $true
        for ($offset = 0; $offset -lt $pattern.Length -and $match; $offset++) {
            $match = $bytes[$index + $offset] -eq $pattern[$offset]
        }
        if ($match) { $at = $index }
    }
    $edited = Join-Path $copied 'pdd_stop_edited.dem'
    if ($at -ge 0) { $bytes[$at + $pattern.Length - 1] = [byte][char]'8'; [IO.File]::WriteAllBytes($edited, $bytes) }
    $result = if ($at -ge 0) { @(Get-DemoReport $validator $edited) } else { @() }
    Test-Check 'editing a recorded setting fails the signature' (
        $at -ge 0 -and @($result -match '^  signature: invalid').Count -eq 1
    ) (
        ($result | Select-Object -First 3) -join ' | '
    )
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
Remove-Item -LiteralPath $data -Recurse -Force -ErrorAction Continue
Write-Host 'PASS'
exit 0

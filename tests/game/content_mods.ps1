#!/usr/bin/env pwsh
# A content mod marks a run unverified unless its files are the approved ones, and the demos say which are loaded and
# what they show. Runs tests/game/content_mods.cfg twice through scripts/game_test.ps1, with the example hud_theme as
# the SDK lays it out and with one file of it changed, and checks the badge, p2sr_status and the demo with the build's
# demo_validator. Exit code 0 when every check passed.
#
#   powershell -NoProfile -File tests/game/content_mods.ps1
param(
    [string]$Build = '',
    [string]$Game = '',
    # keep the runs' user data folders (logs, captures) after a pass
    [switch]$KeepData
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
. (Join-Path $repo 'scripts/lib/game_process.ps1')
. (Join-Path $repo 'scripts/lib/test_checks.ps1')
if (-not $Build) { $Build = Get-BuildFolder }

$validator = Join-Path $Build $(if ($onWindows) { 'demo_validator.exe' } else { 'demo_validator' })
$example = Join-Path $Build 'example_mods/hud_theme'
foreach ($needed in $validator, $example) {
    if (-not (Test-Path -LiteralPath $needed)) { Write-Host "skipped: no $needed; run scripts/build.ps1 first"; exit 2 }
}

$failed = $false

# "record" writes into the test profile, which goes when the game closes: the demos are copied out at the cfg's
# cmods_copy line. the profile is the one whose console.log names this run.
function Copy-Demos([Management.Automation.Job]$run, [string]$leaf, [string]$copied) {
    $profiles = Join-Path ([IO.Path]::GetTempPath()) 'p2sr-test'
    $deadline = (Get-Date).AddSeconds(295)
    while ((Get-Date) -lt $deadline -and $run.State -eq 'Running') {
        Start-Sleep -Milliseconds 100
        foreach ($folder in Get-ChildItem -LiteralPath $profiles -Directory -ErrorAction SilentlyContinue) {
            $console = Join-Path $folder.FullName 'portal2/console.log'
            if (-not (Test-Path -LiteralPath $console)) { continue }
            $there = Select-String -LiteralPath $console -SimpleMatch "cmods_copy $leaf" -Quiet -ErrorAction SilentlyContinue
            if (-not $there) { continue }

            Get-ChildItem -LiteralPath (Split-Path -Parent $console) -Filter 'cmods*.dem' | Copy-Item -Destination $copied
            return
        }
    }
}

# one run with this copy of the example: its log, and the validator's report of its demo.
function Invoke-Run([string]$name, [scriptblock]$change) {
    $data = Join-Path ([IO.Path]::GetTempPath()) ('p2sr-test-data-' + [guid]::NewGuid().ToString('N'))
    New-Item -ItemType Directory -Force -Path (Join-Path $data 'mods'), (Join-Path $data 'recorded') | Out-Null
    $data = (Resolve-Path -LiteralPath $data).Path
    $leaf = Split-Path -Leaf $data
    Copy-Item -LiteralPath $example -Destination (Join-Path $data 'mods') -Recurse
    & $change (Join-Path $data 'mods/hud_theme')
    Write-TestSettings $data "mods.hud_theme = 1`n"

    $script = Join-Path $data 'content_mods.cfg'
    $text = Get-Content -LiteralPath (Join-Path $PSScriptRoot 'content_mods.cfg') -Raw
    # The hidden Linux display is half the size of the Windows test window.
    if ($onWindows) {
        $text = $text.Replace('{SIZE}', '1280 720').Replace('{DRAG}', '545 30 600 300')
    } else {
        $text = $text.Replace('{SIZE}', '640 360').Replace('{DRAG}', '273 15 300 150')
    }
    [IO.File]::WriteAllText($script, $text.Replace('{LEAF}', $leaf))

    $arguments = @{ Script = $script; DataFolder = $data; TimeoutSeconds = 300; Build = $Build }
    if ($Game) { $arguments.Game = $Game }
    $run = Start-Job -ScriptBlock {
        param($gameTest, $arguments)
        & $gameTest @arguments 6>&1 | ForEach-Object { "$_" }
        "game test exit $LASTEXITCODE"
    } -ArgumentList (Join-Path $repo 'scripts/game_test.ps1'), $arguments

    Copy-Demos $run $leaf (Join-Path $data 'recorded')
    $output = Receive-Job -Job $run -Wait
    Remove-Job -Job $run
    Test-Check "${name}: the game test passed" (@($output -match 'game test exit 0').Count -eq 1) (
        ($output | Select-Object -Last 3) -join ' | '
    )

    $demo = Join-Path $data 'recorded/cmods.dem'
    $report = @()
    if (Test-Path -LiteralPath $demo) { $report = @(Get-DemoReport $validator $demo) }
    $log = @(Get-Content -LiteralPath (Join-Path $data 'logs/console.log') -Encoding UTF8 -ErrorAction SilentlyContinue)
    @{ Data = $data; Log = $log; Report = $report }
}

# the badge p2sr_mode printed after a marker.
function Get-Badge([string[]]$log, [string]$marker) {
    $at = [array]::IndexOf(@($log | ForEach-Object { $_.Trim() }), $marker)
    if ($at -lt 0) { return '' }

    ($log | Select-Object -Skip ($at + 1) -First 12) -join ' | '
}

# the same checks for both runs.
function Test-Run([string]$name, $run, [bool]$approved) {
    $word = if ($approved) { 'approved' } else { 'not approved' }
    foreach ($marker in 'cmods_direct', 'cmods_practice') {
        $badge = Get-Badge $run.Log $marker
        $marked = $badge -match "Unverified content mod loaded"
        Test-Check "${name}: the badge at $marker" ($badge -and $marked -ne $approved) $badge
    }

    $status = @($run.Log -match 'hud_theme\s+1\.0\.0\s+content') -join ' | '
    Test-Check "${name}: p2sr_status says so too" ($status -and ($status -match '\(unverified\)') -ne $approved) $status

    $mods = @($run.Report -match 'content mod') -join ' | '
    Test-Check "${name}: the demo names it with its hash" (
        $mods -match "start, tick \d+: content mod hud_theme $word [0-9a-f]{64}"
    ) $mods

    $changes = @($run.Report -match 'content HUD')
    $detail = $changes -join ' | '
    $changes | ForEach-Object { Write-Host "  $_" }
    Test-Check "${name}: the demo follows its HUD element" (
        $changes.Count -eq 4 -and
            $changes[0] -match 'start, tick \d+: content HUD element hud_theme_big_timer top_left at 0\.4200 0\.0300' -and
            $changes[1] -match 'change at tick \d+: content HUD element hud_theme_big_timer \w+ at ' -and
            $changes[1] -notmatch '0\.4200 0\.0300' -and
            $changes[2] -match 'change at tick \d+: content HUD none' -and
            $changes[3] -match 'change at tick \d+: content HUD element hud_theme_big_timer top_left at 0\.4200 0\.0300'
    ) $detail
}

$first = Invoke-Run 'as shipped' { }
Test-Run 'as shipped' $first $true

# a comment added to the document; the manifest still says "allowed".
$second = Invoke-Run 'edited' {
    param($mod)
    Add-Content -LiteralPath (Join-Path $mod 'big_timer.rml') -Value '<!-- edited -->'
}
Test-Run 'edited' $second $false

if (-not $KeepData -and -not $failed) {
    Remove-Item -LiteralPath $first.Data, $second.Data -Recurse -Force -ErrorAction SilentlyContinue
}
if ($failed) { exit 1 }
Write-Host 'PASS'
exit 0

#!/usr/bin/env pwsh
# Takeovers set up on the main menu's Practice screen before the level starts: in single player, and in Solo Co-op with
# and without a recorded partner. Take over is chosen there with the WR, the point picked and Start pressed; then
# nothing else is. Checks in console.log that the run hands over on the first level start, and that a restart is
# a retry to the same tick. Exits 1 when a check fails.
#
#   pwsh tests/game/takeover_menu.ps1
#   pwsh tests/game/takeover_menu.ps1 -Cases orange
# The network must reach the boards.
param(
    [ValidateSet('single', 'orange', 'both')][string[]]$Cases = @('single', 'orange', 'both'),
    # which of the run's points, by its number in the list; 0 is Your point.
    [int]$Point = 2,
    # how far our game may be from the run at the handover, in units.
    [double]$Units = 3.0,
    # a file that gets the game's console lines.
    [string]$Out = '',
    [string]$Build = '',
    [string]$Game = ''
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
. (Join-Path $repo 'scripts/lib/test_settings.ps1')

$script:failed = $false
function Test-Check([string]$Name, [bool]$Passed, [string]$Detail) {
    if ($Passed) { Write-Host "ok: $Name" } else { Write-Host "FAIL: $Name ($Detail)"; $script:failed = $true }
}

function Get-Script {
    # the menu, its Practice screen, and the point from its list, whose entries are counted from 1.
    $lines = @('p2sr_wait 30', 'engine_no_focus_sleep 0', 'p2sr_compare wr', 'p2sr_ui_probe main_menu "select(2)"', 'p2sr_wait_seconds 25')
    $lines += 'p2sr_ui_probe practice "dropdown_open(row.id)"', 'p2sr_wait 30'
    $lines += "p2sr_test_pointer glide @practice `"dropdown_pick(item.index)#$($Point + 1)`" 0", 'p2sr_wait 10'
    $lines += 'p2sr_test_pointer click', 'p2sr_wait 30'

    # Start, and nothing more until the player has the controls.
    $lines += 'echo START', 'p2sr_ui_probe practice "start()"', 'p2sr_wait_event level_start 180', 'p2sr_wait_seconds 25'
    $lines += 'p2sr_status', 'echo RETRY', 'p2sr_restart', 'p2sr_wait_seconds 8', 'p2sr_pass'
    return $lines
}

function Test-Case([string]$Case) {
    $map = if ($Case -eq 'single') { 'sp_a1_intro5' } else { 'mp_coop_doors' }
    $data = Join-Path ([IO.Path]::GetTempPath()) ('p2sr-test-data-' + [guid]::NewGuid().ToString('N'))
    New-Item -ItemType Directory -Force -Path $data | Out-Null
    try {
        # the choices the screen remembers. an orange partner leaves the player blue; without one they are orange.
        $robot = if ($Case -eq 'both') { 'blue' } else { 'orange' }
        $partner = if ($Case -eq 'both') { 0 } else { 1 }
        Write-TestSettings $data @('console_details = 1', "recorded_partner_robot = `"$robot`"",
            "practice.last_map = `"$map`"", 'practice.challenge_mode = 1', 'practice.take_over = 1',
            "practice.with_partner = $partner")

        $script = Join-Path $data 'takeover_menu.cfg'
        Set-Content -LiteralPath $script -Value ((Get-Script) -join "`n") -Encoding ASCII

        $arguments = @{ Script = $script; DataFolder = $data; TimeoutSeconds = 600; InstantSavestates = $true }
        if ($Build) { $arguments.Build = $Build }
        if ($Game) { $arguments.Game = $Game }
        & (Join-Path $repo 'scripts/game_test.ps1') @arguments 6>&1 | Select-Object -Last 1 |
            ForEach-Object { Write-Host "$_" }
        Test-Check "$Case`: the game run" ($LASTEXITCODE -eq 0) "exit code $LASTEXITCODE"

        $log = @(Get-Content -LiteralPath (Join-Path $data 'logs/console.log') -Encoding UTF8)
        if ($Out) { $log | Add-Content -LiteralPath $Out -Encoding UTF8 }
    } finally {
        Remove-Item -LiteralPath $data -Recurse -Force -ErrorAction Continue
    }

    # the handover after each echoed marker, and what loaded before it.
    $found = @{}
    $part = ''
    $loads = @{ START = 0; RETRY = 0 }
    foreach ($line in $log) {
        if ($line -match '^(START|RETRY)\s*$') { $part = $Matches[1] }
        elseif ($line -match 'takeover: yours at run tick (\d+) \((.+), \d+ into the run\), our game ([\d.]+)') {
            $found[$part] = @{ Tick = [int]$Matches[1]; Name = $Matches[2]; Off = [double]$Matches[3] }
        }
        elseif ($part -and $line -match 'calling mapspawn') { ++$loads[$part] }
    }

    $first = $found['START']
    $again = $found['RETRY']
    if ($first) { Write-Host "  $($first.Name), run tick $($first.Tick), $($first.Off) units off" }

    Test-Check "$Case`: the first start hands over" ($first -and $first.Off -le $Units) 'no handover on the run'
    Test-Check "$Case`: a restart is a retry" (
        $first -and $again -and [Math]::Abs($first.Tick - $again.Tick) -le 1 -and $loads.RETRY -eq 0
    ) "loaded $($loads.RETRY) times, tick $($again.Tick)"
}

foreach ($case in $Cases) { Test-Case $case }

if ($script:failed) { Write-Host 'FAIL'; exit 1 }
Write-Host 'PASS'

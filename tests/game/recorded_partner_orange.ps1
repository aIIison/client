#!/usr/bin/env pwsh
# You play Blue or Orange with a recorded partner: two hidden runs. Both need the
# network. Exit code 0 when every check passed.
#
#   pwsh tests/game/recorded_partner_orange.ps1
param(
    [string]$Build = '',
    [string]$Game = ''
)

# What the two runs check:
# You play Blue or Orange with a recorded partner: two hidden runs
# through scripts/game_test.ps1, each with a user data folder of its own.
# - tests/game/recorded_partner_orange.cfg with recorded_partner_robot = blue
#   (the partner's robot), so the player is orange: on Doors and on Behind The
#   Scenes the player is the second split-screen player, the partner plays
#   blue from the WR's blue demo and moves, the ghost and the timer compare
#   against the WR run as its orange runner ran it, and the player's arrival
#   on the flags finishes Doors.
# - tests/game/recorded_partner_name.cfg with the default config: the WR's
#   orange partner on Doors is listed under its runner's name, and name2 is
#   back to its old value once the session ends.

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
. (Join-Path $repo 'scripts/lib/test_settings.ps1')
$failed = $false
$folders = @()

# helpers: a check, a pattern's first group per line, one hidden run.
function Test-Check([string]$name, [bool]$ok, [string]$detail) {
    if ($ok) { Write-Host "ok: $name ($detail)" } else { Write-Host "FAIL: $name ($detail)"; $script:failed = $true }
}

function Get-Matches([string[]]$lines, [string]$pattern) {
    return , @(
        $lines |
            ForEach-Object { [regex]::Match($_, $pattern) } |
            Where-Object Success |
            ForEach-Object { $_.Groups[1].Value }
    )
}

# one run of a cfg with this config; its console.log's lines, or null when the run failed.
function Invoke-Run([string]$cfg, [string]$config) {
    $data = Join-Path ([IO.Path]::GetTempPath()) ('p2sr-test-data-' + [guid]::NewGuid().ToString('N'))
    New-Item -ItemType Directory -Force -Path $data | Out-Null
    Write-TestSettings $data $config
    $script:folders += $data
    $arguments = @{ Script = (Join-Path $PSScriptRoot $cfg); DataFolder = $data; TimeoutSeconds = 420 }
    if ($Build) { $arguments.Build = $Build }
    if ($Game) { $arguments.Game = $Game }
    & (Join-Path $repo 'scripts/game_test.ps1') @arguments 6>&1 | ForEach-Object { Write-Host "$_" }
    if ($LASTEXITCODE -ne 0) {
        Test-Check "the game test $cfg ran" $false "user data kept in $data"
        return $null
    }
    return , @(Get-Content -LiteralPath (Join-Path $data 'logs/console.log') -Encoding UTF8)
}

# You play Orange.
$lines = Invoke-Run 'recorded_partner_orange.cfg' "recorded_partner_robot = `"blue`"`n"
if ($lines) {

    # what the run printed.
    $partners = Get-Matches $lines 'recorded_partner: (mp_coop_\w+ plays \w+) from'
    $forced = Get-Matches $lines '"in_forceuser" = "(\d)"'
    $ghosts = Get-Matches $lines 'ghost: (\w+ WR ghost for mp_coop_\w+)'
    $compared = Get-Matches $lines 'compare: (wr \(.+\) on mp_coop_\w+),'
    $blue = Get-Matches $lines 'p2sr_debug_drive: player 0 known 1 at (\S+ \S+)'
    $orange = Get-Matches $lines 'p2sr_debug_drive: player 1 known 1 at (\S+ \S+)'
    $splits = Get-Matches $lines 'hud splits: (.+)$'
    Test-Check 'the partner plays blue in both chambers' (
        ($partners -join ', ') -eq 'mp_coop_doors plays blue, mp_coop_teambts plays blue'
    ) (
        $partners -join ', '
    )
    Test-Check 'the player is orange in both' (($forced -join ' ') -eq '1 1') "in_forceuser $($forced -join ' ')"
    $raced = ($ghosts | Select-Object -Unique) -join ', '
    Test-Check 'the ghost races the orange runner' (
        $raced -eq 'orange WR ghost for mp_coop_doors, orange WR ghost for mp_coop_teambts'
    ) $raced
    Test-Check 'the timer compares against the WR run' (
        @($compared | Where-Object { $_ -like '*mp_coop_doors' }).Count -ge 1 -and
            @($compared | Where-Object { $_ -like '*mp_coop_teambts' }).Count -ge 1
    ) (
        ($compared | Select-Object -Unique) -join '; '
    )
    if ($blue.Count -ge 4 -and $orange.Count -ge 4) {
        Test-Check 'the blue partner moves, the orange player stays' (
            $blue[0] -ne $blue[1] -and
                $blue[2] -ne $blue[3] -and
                $orange[0] -eq $orange[1] -and
                $orange[2] -eq $orange[3]
        ) "blue $($blue -join ' / '); orange $($orange -join ' / ')"
    } else {
        Test-Check 'every position was logged' $false "$($blue.Count) blue, $($orange.Count) orange"
    }
    Test-Check 'the player on the flags finishes Doors' (
        (Get-Matches $lines '(run finished: Doors)').Count -eq 1 -and
            $splits.Count -ge 2 -and
            $splits[1] -match 'Flags x'
    ) (
        $splits -join ' | '
    )
    Test-Check 'the orange ground split fired in Behind The Scenes' (
        $splits.Count -ge 3 -and $splits[-1] -match '^Ground x'
    ) $splits[-1]
}

# You play Blue: the orange partner's runner on the scoreboard.
$lines = Invoke-Run 'recorded_partner_name.cfg' ''
if ($lines) {
    $runner = Get-Matches $lines "recorded_partner: mp_coop_doors plays orange from (.+)'s demo"
    $listed = Get-Matches $lines '#\s+\d+ 2 "(.*)" BOT'
    $values = Get-Matches $lines '"name2" = "(.*?)"'
    Test-Check 'the second player has the runner''s name' (
        $runner.Count -eq 1 -and $listed.Count -eq 1 -and $listed[0] -eq $runner[0]
    ) "runner $($runner -join ''), listed $($listed -join '')"
    Test-Check 'name2 is given back' ($values.Count -eq 2 -and $values[0] -eq $values[1]) ($values -join ' -> ')
}

if ($failed) {
    Write-Host "user data kept in $($folders -join ', ')"
    exit 1
}

$folders | ForEach-Object { Remove-Item -LiteralPath $_ -Recurse -Force -ErrorAction Continue }
Write-Host 'PASS'
exit 0

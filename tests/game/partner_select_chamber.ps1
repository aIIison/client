#!/usr/bin/env pwsh
# Select chamber in a session with a recorded partner opens the Practice screen over the paused map: one hidden run of
# tests/game/partner_select_chamber.cfg through scripts/game_test.ps1. Its log says that Escape changed nothing, that
# the next chamber started with the other robot and the other timing, and that None started it without the partner.
# -Pictures keeps the run's pictures in that folder. Needs the network (the boards and the demos). Exit code 0 when
# every check passed.
#
#   pwsh tests/game/partner_select_chamber.ps1
param(
    [string]$Pictures = '',
    [string]$Build = '',
    [string]$Game = ''
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
. (Join-Path $repo 'scripts/lib/test_checks.ps1')
. (Join-Path $repo 'scripts/lib/test_settings.ps1')
$failed = $false

$data = Join-Path ([IO.Path]::GetTempPath()) ('p2sr-test-data-' + [guid]::NewGuid().ToString('N'))
# the row's value is the partner's robot: "orange" is You play Blue.
Write-TestSettings $data @('console_details = 1', 'recorded_partner_robot = "orange"',
    'recorded_partner_timing = "adaptive"', 'practice.last_map = "mp_coop_doors"', 'practice.challenge_mode = 1',
    'practice.with_partner = 1')

$arguments = @{
    Script = (Join-Path $PSScriptRoot 'partner_select_chamber.cfg'); DataFolder = $data; TimeoutSeconds = 600
}
if ($Build) { $arguments.Build = $Build }
if ($Game) { $arguments.Game = $Game }
& (Join-Path $repo 'scripts/game_test.ps1') @arguments 6>&1 | ForEach-Object { Write-Host "$_" }
$ran = $LASTEXITCODE -eq 0

if ($Pictures) {
    New-Item -ItemType Directory -Force -Path $Pictures | Out-Null
    Copy-Item -Path (Join-Path $data 'logs/select_chamber_*.bmp') -Destination $Pictures
}

if (-not $ran) {
    Write-Host "FAIL: the game test didn't run through; user data kept in $data"
    exit 1
}

# what the log says from one marker to the next.
$lines = @(Get-Content -LiteralPath (Join-Path $data 'logs/console.log') -Encoding UTF8 | ForEach-Object { $_.Trim() })
$lines += 'END'
$opened = (Get-Between $lines 'OPEN' 'START') -split "`n"
$started = (Get-Between $lines 'START' 'ALONE') -split "`n"
$alone = (Get-Between $lines 'ALONE' 'END') -split "`n"

$plays = 'recorded_partner: (mp_coop_\w+ plays \w+) from'
$body = 'partner body: (\S+)'
$closed = 'ui probe\s+(practice isn.t open)'

$loads = @($opened -match 'calling mapspawn').Count
$again = @($lines -match 'You play changed').Count
Test-Reading 'Escape starts nothing again' ($loads -eq 0 -and $again -eq 0) "$loads loads, $again starts again"
Test-Reading 'Escape leads back to the pause menu' ((Get-Matches $opened $closed).Count -eq 1) ''

$menu = (Get-Matches $opened 'pause menu: (.+)') -join ', '
Test-Reading 'a second Escape goes on with the map' ($menu -like 'closed, game running*') $menu

$partner = (Get-Matches $opened $body) -join ', '
Test-Reading 'the partner in play keeps its timing' ($partner -and $partner -ne 'exact') $partner

$partner = (Get-Matches $started $plays) -join ', '
Test-Reading 'the next chamber starts with the other robot' ($partner -eq 'mp_coop_race_2 plays blue') $partner

$forced = (Get-Matches $started '"in_forceuser" = "(\d)"') -join ' '
Test-Reading 'the player is Orange there' ($forced -eq '1') "in_forceuser $forced"

$timing = (Get-Matches $started $body) -join ', '
Test-Reading 'its partner plays in Exact' ($timing -eq 'exact') $timing

$partner = (Get-Matches $alone $plays) -join ', '
Test-Reading 'None starts it without the partner' (-not $partner) $partner
Test-Reading 'then Select chamber is still the Practice screen' ((Get-Matches $alone $closed).Count -eq 0) ''

if ($failed) {
    Write-Host "user data kept in $data"
    exit 1
}
Remove-Item -LiteralPath $data -Recurse -Force -ErrorAction Continue
Write-Host 'PASS'
exit 0
